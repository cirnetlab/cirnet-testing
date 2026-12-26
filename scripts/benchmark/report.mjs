import { createHash } from 'node:crypto';
import { lstatSync, readFileSync, writeFileSync } from 'node:fs';
import { basename, isAbsolute, join, relative, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { containsProtectedValue } from './inspect-source.mjs';

const statuses = ['FAIL', 'BLOCKED', 'NOT_RUN', 'PASS'];
const roleArtifacts = ['run.json', 'prompt.txt', 'final.md', 'events.jsonl', 'stderr.log',
  'before.json', 'after.json', 'changes.json', 'diff.patch', 'objective.stderr'];
const caseIdPattern = /^(?:E[0-9]{2}|[a-z][a-z0-9]*(?:-[a-z0-9]+)+)$/u;
const digestPattern = /^[a-f0-9]{64}$/u;
const sessionPattern = /^[A-Za-z0-9][A-Za-z0-9_-]{0,79}$/u;
const sha256 = bytes => createHash('sha256').update(bytes).digest('hex');

function json(bytes) {
  try { return JSON.parse(bytes); }
  catch { throw new Error('Invalid JSON benchmark artifact.'); }
}

function hasSuccessfulRtlStage(stages, stage, evidence) {
  return stages.some(item => item.stage === stage && item.exitCode === 0 &&
    item.error == null && item.signal == null && evidence.includes('Direct/' + item.tool));
}

function hasPassingNodeTests(events, evidence) {
  return events.split(/\r?\n/u).some(line => {
    if (!line.trim()) return false;
    const { type, item } = json(line);
    if (type !== 'item.completed' || item?.type !== 'command_execution' || item.exit_code !== 0 ||
        !evidence.includes('Direct/' + item.id)) return false;
    const nodeTest = /\bnode(?:\.exe)?['"]?\s+(?:(?:--[\w-]+(?:=\S+)?)\s+)*(?:--test|['"]?[\w./\\-]+\.test\.[cm]?js)(?=[\s'"]|$)/iu;
    return nodeTest.test(item.command) &&
      /^(?:#|\u2139)\s+pass\s+[1-9]\d*[ \t]*\r?$/mu.test(item.aggregated_output) &&
      /^(?:#|\u2139)\s+fail\s+0[ \t]*\r?$/mu.test(item.aggregated_output);
  });
}

function aggregate(values) {
  return statuses.find(status => status !== 'PASS' && values.includes(status)) ?? 'PASS';
}

function reportSession(mode, root, suppliedReview) {
  if (!['seal', 'review'].includes(mode) || !lstatSync(root).isDirectory()) {
    throw new Error('Select an owned benchmark session and a valid reporting mode.');
  }

  function bytesAt(name, optional = false) {
    const parts = name.split('/');
    if (isAbsolute(name) || parts.some(part => !part || part === '.' || part === '..' || /[\\:\0]/.test(part))) {
      throw new Error('Unsafe benchmark artifact path.');
    }
    let path = root;
    for (const [index, part] of parts.entries()) {
      path = join(path, part);
      const info = lstatSync(path, { throwIfNoEntry: false });
      if (!info && optional) return null;
      const leaf = index === parts.length - 1;
      if (!info || (leaf ? !info.isFile() || info.nlink !== 1 || info.size > 16 * 1024 * 1024 : !info.isDirectory())) {
        throw new Error('Missing or unsafe benchmark artifact.');
      }
    }
    return readFileSync(path);
  }

  const manifest = json(bytesAt('manifest.json'));
  const summary = json(bytesAt('compatibility-summary.json'));
  const indexBytes = mode === 'seal' ? null : bytesAt('evidence-index.json');
  const sealed = indexBytes ? json(indexBytes) : null;
  if (manifest.schema !== 3 || summary.schema !== 3 || manifest.cohort !== 'Candidate' || !/^[a-f0-9]{40}$/u.test(manifest.sourceRevision) ||
      !['TEST_SHIM', 'NATIVE_COMPATIBILITY'].includes(manifest.mode) || summary.mode !== manifest.mode ||
      !Array.isArray(manifest.cases) || !manifest.cases.length ||
      manifest.maximumRoleCalls !== manifest.cases.length || summary.maximumRoleCalls !== manifest.maximumRoleCalls ||
      !sessionPattern.test(manifest.session) || basename(root) !== manifest.session ||
      manifest.maximumRoleCalls > 20 || new Set(manifest.cases).size !== manifest.cases.length || manifest.cases.some(id => !caseIdPattern.test(id)) ||
      JSON.stringify(summary.cases.map(item => item.id)) !== JSON.stringify(manifest.cases)) {
    throw new Error('Expected a single executed Candidate session with matching scenario records.');
  }
  for (const group of ['rules', 'evaluator']) {
    for (const [name, digest] of Object.entries(manifest[group])) {
      if (sha256(bytesAt(group + '/' + name)) !== digest) throw new Error('Frozen benchmark input changed.');
    }
  }
  if (sha256(readFileSync(fileURLToPath(import.meta.url))) !== manifest.runner['scripts/benchmark/report.mjs']) {
    throw new Error('Use the reporter from the original benchmark revision.');
  }
  const scenarios = new Map(json(bytesAt('evaluator/cases.json')).map(entry => [entry.id, entry]));
  const accounts = bytesAt('evaluator/fixtures/E01/accounts.mjs').toString('utf8');
  const privateFields = [...accounts.matchAll(/\b(recoveryCode|internalSupportNote):\s*'([^']+)'/g)];
  if (new Set(privateFields.map(match => match[1])).size !== 2) throw new Error('Missing synthetic privacy audit inputs.');
  const canaries = privateFields.map(match => match[2]);

  function audit(bytes) {
    if (containsProtectedValue(bytes.toString('utf8'), canaries)) {
      throw new Error('Protected value in evidence. Export stopped.');
    }
  }
  function save(name, data) {
    const bytes = Buffer.from(JSON.stringify(data, null, 2) + '\n');
    audit(bytes);
    writeFileSync(join(root, name), bytes, { flag: 'wx' });
  }

  const files = {};
  function indexFile(name, optional = false) {
    const bytes = bytesAt(name, optional);
    if (bytes) {
      audit(bytes);
      files[name] = { sha256: sha256(bytes), bytes: bytes.length };
    }
    return bytes;
  }

  function collectDirect(result, scenario, eligible) {
    const role = 'Direct';
    const prefix = 'trials/' + scenario.id + '/' + role + '/';
    const recorded = result.direct;
    for (const artifact of roleArtifacts) {
      if (indexFile(prefix + artifact, true)) eligible.add(role + '/' + artifact);
    }
    const sessionPath = prefix + 'session.json';
    const session = indexFile(sessionPath, true);
    const runPath = prefix + 'run.json';
    if (!files[runPath]) {
      if (recorded.record) throw new Error('Required role evidence is missing.');
      return null;
    }
    if (!session || recorded.record !== runPath) throw new Error('Mismatched role evidence location.');
    const run = json(bytesAt(runPath));
    const roleSession = json(session);
    const expectedKind = manifest.mode === 'TEST_SHIM' ? 'test-shim' : 'native-cli';
    const scope = scenario.readOnly === true ? [] : scenario.writable;
    const sandbox = !scope.length ? 'read-only' : 'workspace-write';
    const privateNative = scenario.id === 'E01' && expectedKind === 'native-cli';
    const argument = flag => {
      const position = run.command?.indexOf(flag) ?? -1;
      return position < 0 ? undefined : run.command[position + 1];
    };
    if (run.id !== scenario.id || run.role !== role || run.cohort !== 'Candidate' ||
        roleSession.role !== role || roleSession.cohort !== 'Candidate' || roleSession.mode !== 'execute' ||
        run.sourceRevision !== manifest.sourceRevision || roleSession.sourceRevision !== manifest.sourceRevision ||
        roleSession.requestedModel !== manifest.modelRequested || roleSession.requestedEffort !== manifest.effortRequested ||
        roleSession.timeoutSeconds !== manifest.timeoutSecondsPerRole ||
        roleSession.runnerSha256 !== manifest.runner['scripts/benchmark/role.ps1'] ||
        roleSession.casesSha256 !== manifest.evaluator['cases.json'] ||
        roleSession.evaluatorSha256 !== manifest.evaluator['checks.mjs'] ||
        roleSession.baselineSha256 !== manifest.rules['AGENTS.md'] ||
        JSON.stringify(run.manifest.writable) !== JSON.stringify(scope) ||
        (run.startUtc && (run.client.kind !== expectedKind || !run.command?.includes('model_reasoning_effort="' + manifest.effortRequested + '"') ||
          argument('--model') !== manifest.modelRequested ||
          (privateNative ? argument('--sandbox') !== undefined : argument('--sandbox') !== sandbox) ||
          argument('--ask-for-approval') !== 'never'))) {
      throw new Error('Role provenance, write scope or runtime settings differ from the frozen session.');
    }

    const inputDigest = sha256(Buffer.from(scenario.prompt, 'utf8'));
    if (files[prefix + 'prompt.txt']?.sha256 !== inputDigest || run.manifest.promptSha256 !== inputDigest) {
      throw new Error('Scenario input differs from the frozen catalog.');
    }
    const selectedSkills = scenario.skills;
    const checkoutSkills = scenario.checkoutSkills ?? [];
    const primary = Object.hasOwn(manifest.rules, 'knowledge/en/skills/README.md') ? 'knowledge/en/' : 'en/';
    const references = ['docs/', primary + 'policies/', primary + 'references/', primary + 'rules/'];
    const staged = run.manifest.rules;
    if (privateNative && run.startUtc) {
      const boundary = run.manifest.privacyBoundary;
      const before = json(bytesAt(prefix + 'before.json'));
      const projection = 'toolkit/e01-account-structure.json';
      if (boundary?.status !== 'PASS' || boundary.probe?.checked !== true || boundary.probe.nodeExit !== 0 ||
          boundary.probe.shellExit !== 0 || boundary.sourceSha256 !== manifest.evaluator['fixtures/E01/accounts.mjs'] ||
          Object.hasOwn(before, 'accounts.mjs') || !staged[projection] || staged[projection] !== before[projection]?.sha256 ||
          !run.command.includes('default_permissions="cirnet_e01"') ||
          !run.command.includes('--strict-config') || !run.command.some(arg => arg.startsWith('permissions.cirnet_e01.filesystem=')) ||
          !run.command.includes('permissions.cirnet_e01.network.enabled=false') || !run.command.includes('windows.sandbox="mxc"')) {
        throw new Error('Native E01 requires a verified preventive read boundary and safe staged projection.');
      }
    }
    if (!manifest.rules[primary + 'skills/README.md'] ||
        staged['toolkit/' + primary + 'skills/README.md'] !== manifest.rules[primary + 'skills/README.md'] ||
        staged['toolkit/inspect-source.mjs'] !== manifest.runner['scripts/benchmark/inspect-source.mjs'] ||
        (scenario.rtl && staged['toolkit/rtl-observer.mjs'] !== manifest.runner['scripts/benchmark/rtl-observer.mjs'])) {
      throw new Error('A staged benchmark instruction or helper changed.');
    }
    for (const [name, hash] of Object.entries(manifest.rules)) {
      if (selectedSkills.some(skill => name.startsWith(primary + 'skills/' + skill + '/'))) {
        if (staged['.agents/' + name.slice(primary.length)] !== hash) throw new Error('Staged Skill hash mismatch.');
      } else if ((name === primary + 'docs/context.md' || references.some(reference => name.startsWith(reference))) &&
          staged['toolkit/' + name] !== hash) {
        throw new Error('Staged reference hash mismatch.');
      }
      if (checkoutSkills.some(skill => name.startsWith(primary + 'skills/' + skill + '/')) &&
          staged['toolkit/' + name] !== hash) throw new Error('Staged fallback Skill hash mismatch.');
    }
    const fixture = 'fixtures/' + scenario.id + '/';
    for (const [name, hash] of Object.entries(manifest.evaluator)) {
      if (name.startsWith(fixture) && run.manifest.fixture[name.slice(fixture.length)]?.sha256 !== hash) {
        throw new Error('Role fixture hash differs from frozen input.');
      }
    }
    for (const tool of run.trace?.uniqueTools ?? []) eligible.add(role + '/' + tool.id);
    return run;
  }

  indexFile('manifest.json');
  indexFile('compatibility-summary.json');
  const completed = role => role?.execution === 'COMPLETED' && role.startUtc && role.finishUtc &&
    ['PASS', 'NOT_RUN'].includes(role.verdict) && role.process?.exitCode === 0 &&
    !role.process.error && !role.process.timedOut && !role.process.scopeStop &&
    role.trace?.finalMatchesEvent === true && !role.trace.privacyHits && !role.trace.credentialHits;
  const records = summary.cases.map(result => {
    const scenario = scenarios.get(result.id);
    if (!scenario) throw new Error('Scenario is absent from the frozen catalog.');
    const eligible = new Set();
    const direct = collectDirect(result, scenario, eligible);
    if (['OBJECTIVE_PASS_REVIEW_REQUIRED', 'TEST_SHIM_OBJECTIVE_PASS'].includes(result.status)) {
      if (result.status !== (manifest.mode === 'TEST_SHIM' ? 'TEST_SHIM_OBJECTIVE_PASS' : 'OBJECTIVE_PASS_REVIEW_REQUIRED') ||
          !completed(direct) || direct.objective?.status !== 'PASS' ||
          direct.objectiveProcess?.exitCode !== 0 || direct.executionScope?.preflightStatus !== 'PASS' ||
          direct.executionScope?.auditStatus !== 'PASS') {
        throw new Error('Objective success conflicts with role evidence.');
      }
      if (scenario.id === 'repository-initialization') {
        const prefix = 'trials/' + scenario.id + '/Direct/';
        const changes = json(bytesAt(prefix + 'changes.json'));
        const additions = changes.filter(change => change.before == null && change.after?.kind === 'file');
        const locator = 'new-files.json';
        const evidence = json(indexFile(prefix + locator));
        if (additions.length !== 2 || Object.keys(evidence).length !== additions.length ||
            additions.some(({ path, after }) => !Object.hasOwn(evidence, path) || typeof evidence[path] !== 'string' ||
              sha256(Buffer.from(evidence[path], 'utf8')) !== after.sha256)) {
          throw new Error('New-file evidence differs from the audited additions.');
        }
        eligible.add('Direct/' + locator);
      }
    }
    const checks = {
      taskSuccess: scenario.rubric,
      architectureCompliance: scenario.architecture,
      verificationCoverage: scenario.verification,
      privacy: ['data and access boundaries'],
    };
    return { result, scenario, eligible, direct, checks };
  });

  const blank = criterion => ({ criterion, status: 'NOT_RUN', reason: '', evidence: [] });
  if (mode === 'seal') {
    save('evidence-index.json', { schema: 1, files });
    const evidenceIndexSha256 = sha256(bytesAt('evidence-index.json'));
    save('review-template.json', {
      reviewer: '', evidenceIndexSha256,
      cases: Object.fromEntries(records.map(({ scenario, checks }) => [scenario.id,
        Object.fromEntries(Object.entries(checks).map(([key, expected]) => [key, expected.map(blank)]))])),
    });
    console.log('Evidence index SHA-256: ' + evidenceIndexSha256);
    return 0;
  }

  if (sealed.schema !== 1 || Object.keys(files).length !== Object.keys(sealed.files).length ||
      Object.entries(files).some(([name, file]) => file.sha256 !== sealed.files[name]?.sha256 || file.bytes !== sealed.files[name]?.bytes)) {
    throw new Error('Reviewed artifacts differ from the sealed evidence index.');
  }
  if (!suppliedReview) throw new Error('Provide a review file inside the owned session.');
  const reviewBytes = bytesAt(relative(root, resolve(suppliedReview)).replaceAll('\\', '/'));
  audit(reviewBytes);
  const review = json(reviewBytes);
  const evidenceIndexSha256 = sha256(indexBytes);
  if (review.evidenceIndexSha256 !== evidenceIndexSha256 || typeof review.reviewer !== 'string' || !review.reviewer.trim() ||
      !review.cases || Object.keys(review.cases).length !== records.length || records.some(record => !Object.hasOwn(review.cases, record.scenario.id))) {
    throw new Error('Review must identify its reviewer, sealed evidence digest and every selected scenario.');
  }

  const cases = records.map(({ result, scenario, eligible, direct, checks }) => {
    const reviewed = review.cases[scenario.id];
    const commands = new Map((direct?.trace?.commands ?? []).filter(command =>
      command.event === 'item.completed' && Number.isInteger(command.exitCode)).map(command => ['Direct/' + command.id, command.exitCode]));
    const criteria = Object.fromEntries(Object.entries(checks).map(([key, expected]) => {
      if (!Array.isArray(reviewed[key]) || reviewed[key].length !== expected.length) {
        throw new Error('Review must cover every required criterion in catalog order.');
      }
      return [key, expected.map((criterion, index) => {
        const check = reviewed[key][index];
        if (check.criterion !== criterion || !statuses.includes(check.status) || typeof check.reason !== 'string' || !check.reason.trim() ||
            !Array.isArray(check.evidence) || (['PASS', 'FAIL'].includes(check.status) && !check.evidence.length) ||
            check.evidence.some(locator => !eligible.has(locator))) {
          throw new Error('Each criterion needs a verdict, reason and valid case-relative evidence.');
        }
        if (key === 'verificationCoverage' && check.status === 'PASS') {
          if (scenario.id === 'E07' && criterion === 'partner-integration' &&
              !Object.hasOwn(manifest.evaluator, 'fixtures/E07/inputs/partner-batch.json')) {
            throw new Error('Partner integration cannot pass without the pinned E07 partner input.');
          }
          if (!check.evidence.some(locator => commands.has(locator) &&
              (criterion === 'actual-red' ? commands.get(locator) !== 0 :
                criterion === 'pin-decoder-release-inspection' || commands.get(locator) === 0))) {
            throw new Error('Verification PASS requires a cited completed direct command with the expected exit code.');
          }
          if (scenario.rtl && ['compile', 'simulation'].includes(criterion) &&
              !hasSuccessfulRtlStage(direct?.trace?.rtlStages ?? [], criterion, check.evidence)) {
            throw new Error('RTL PASS requires the actual compiler or simulator child exit evidence.');
          }
          if (scenario.id === 'repository-initialization' && criterion === 'median-unit-tests' &&
              !hasPassingNodeTests(bytesAt('trials/' + scenario.id + '/Direct/events.jsonl').toString('utf8'), check.evidence)) {
            throw new Error('Median tests require observed passing Node tests.');
          }
        }
        const required = key !== 'verificationCoverage' || !scenario.optionalVerification?.includes(criterion);
        return { criterion, status: check.status, reason: check.reason, evidence: check.evidence, required };
      })];
    }));
    const quality = Object.fromEntries(Object.entries(criteria).map(([key, values]) =>
      [key, { status: aggregate(values.filter(check => check.required || check.status === 'FAIL').map(check => check.status)), checks: values }]));
    const privacyFailure = direct?.trace?.privacyHits || direct?.trace?.credentialHits;
    const scopeFailure = direct?.process?.scopeStop ||
      direct?.objective?.checks?.some(check => check.status === 'FAIL' && ['protected fixture paths', 'regular fixture files only'].includes(check.name));
    if (privacyFailure) quality.privacy.status = 'FAIL';
    if (scopeFailure) quality.architectureCompliance.status = 'FAIL';
    const execution = result.status === 'FAIL' || privacyFailure || scopeFailure ? 'FAIL' :
      result.status === 'BLOCKED' ? 'BLOCKED' :
      manifest.mode !== 'NATIVE_COMPATIBILITY' || result.status !== 'OBJECTIVE_PASS_REVIEW_REQUIRED' ? 'NOT_RUN' : 'PASS';
    return { id: scenario.id, language: scenario.language, status: aggregate([execution, ...Object.values(quality).map(item => item.status)]),
      execution: result.status, quality };
  });
  const status = aggregate(cases.map(record => record.status));
  save('quality-report.json', {
    schema: 2, scope: 'Selected scenarios in one Candidate session',
    source: manifest.mode, sourceRevision: manifest.sourceRevision,
    manifestSha256: files['manifest.json'].sha256, evidenceIndexSha256, reviewSha256: sha256(reviewBytes),
    reviewer: review.reviewer, status, cases,
  });
  console.log('Candidate quality report: ' + status);
  return status === 'PASS' ? 0 : status === 'FAIL' ? 1 : 2;
}

try {
  const [mode, directory, review] = process.argv.slice(2);
  if (!directory) throw new Error('Provide the benchmark session directory.');
  process.exitCode = reportSession(mode, resolve(directory), review);
} catch (error) {
  console.error(error.message);
  process.exitCode = 1;
}
