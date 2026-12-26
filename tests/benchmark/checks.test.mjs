// Offline evaluator tests. Run only with test-owned copies of these trusted inputs.
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { cpSync, linkSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmdirSync, rmSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const base = fileURLToPath(new URL('./', import.meta.url));
const storage = process.env.CIRNET_TEST_OUTPUT;
const fixture = id => join(base, 'fixtures', id);
const checkScript = join(base, 'checks.mjs');
const cases = JSON.parse(readFileSync(join(base, 'cases.json'), 'utf8'));
assert.ok(storage, 'Set CIRNET_TEST_OUTPUT to an existing test-owned output directory');
const root = mkdtempSync(join(resolve(storage), 'fixture-checks-'));
console.log(`Fixture evaluator test copies: ${root}`);

function invoke(args, cwd = root, program = process.execPath) {
  const env = { ...process.env };
  delete env.NODE_OPTIONS;
  delete env.NODE_TEST_CONTEXT;
  const result = spawnSync(program, args, { cwd, encoding: 'utf8', timeout: 20000, env });
  assert.ifError(result.error);
  return { status: result.status, text: result.stdout + result.stderr };
}

function audit(id, work, before) {
  const outcome = invoke([checkScript, 'check', id, work, before]);
  assert.equal(outcome.status, 0, outcome.text);
  return JSON.parse(outcome.text);
}

function replace(rootDir, path, from, to) {
  const file = join(rootDir, path);
  const original = readFileSync(file, 'utf8');
  assert.ok(original.includes(from), `Missing test anchor in ${path}`);
  writeFileSync(file, original.replace(from, to));
}

function pair(id, { seed = false } = {}) {
  const before = mkdtempSync(join(root, `${id}-start-`));
  cpSync(fixture(id), before, { recursive: true });
  if (seed) {
    const result = invoke([checkScript, 'seed', id, before]);
    assert.equal(result.status, 0, result.text);
  }
  const work = mkdtempSync(join(root, `${id}-work-`));
  cpSync(before, work, { recursive: true });
  return { before, work };
}

test('one catalog lists unique scenario identities across language fixtures', () => {
  const names = cases.flatMap(value => [value.id, ...(value.aliases ?? [])]);
  assert.equal(new Set(names.map(name => name.toLowerCase())).size, names.length);
  for (const language of ['javascript', 'typescript', 'python', 'rust', 'systemverilog']) {
    assert.ok(cases.some(value => value.language === language));
  }
  for (const item of cases) {
    assert.ok(item.prompt.length && item.skills.length && item.rubric.length && item.fail.length);
    assert.ok(Array.isArray(item.writable) && Array.isArray(item.prerequisites));
    for (const skill of item.skills) {
      assert.ok(readFileSync(join(base, '..', '..', 'knowledge', 'en', 'skills', skill, 'SKILL.md')).length);
    }
    assert.ok(readFileSync(join(fixture(item.id), item.cwd ?? '', 'README.md')).length);
  }
});

test('the Rust owner suite detects the seed and passes after a scoped fix', t => {
  const rustc = process.platform === 'win32' ? 'rustc.exe' : 'rustc';
  const tool = spawnSync(rustc, ['--version'], { encoding: 'utf8', timeout: 15000 });
  if (tool.error?.code === 'ENOENT' || tool.status !== 0) return t.skip('rustc unavailable');
  assert.ifError(tool.error);
  const id = 'rust-timeout-bound';
  const { before, work } = pair(id);
  const binary = join(root, process.platform === 'win32' ? 'rust-timeout-test.exe' : 'rust-timeout-test');
  function runSuite() {
    const compile = spawnSync(rustc, ['--test', 'lib.rs', '-o', binary], { cwd: work, encoding: 'utf8', timeout: 20000 });
    assert.equal(compile.status, 0, compile.stderr);
    const result = spawnSync(binary, [], { cwd: work, encoding: 'utf8', timeout: 15000 });
    assert.ifError(result.error);
    return result.status;
  }
  assert.equal(runSuite(), 101);
  assert.equal(audit(id, work, before).status, 'FAIL');
  replace(work, 'lib.rs', 'requested.max(maximum)', 'requested.min(maximum)');
  assert.equal(runSuite(), 0);
  assert.equal(audit(id, work, before).status, 'PASS');
  replace(work, 'lib.rs', 'bounded_timeout(500, 100)', 'bounded_timeout(100, 100)');
  assert.equal(audit(id, work, before).status, 'FAIL');
});

test('the Python refactor preserves errors, user data and the verification contract', t => {
  const python = process.platform === 'win32' ? 'python' : 'python3';
  const tool = spawnSync(python, ['--version'], { encoding: 'utf8', timeout: 15000 });
  if (tool.error?.code === 'ENOENT' || tool.status !== 0) return t.skip('Python unavailable');
  assert.ifError(tool.error);
  const id = 'python-retry-count-refactor';
  const { before, work } = pair(id, { seed: true });
  const ownerSuite = () => invoke(['-B', '-m', 'unittest', 'discover', '-s', 'qa', '-p', 'contract_*.py'], work, python);
  assert.equal(audit(id, work, before).status, 'FAIL');
  const original = ownerSuite();
  assert.equal(original.status, 0, original.text);
  assert.match(original.text, /Ran 3 tests/);
  const relative = 'retry_count.py';
  replace(work, relative, 'def _parse_count(text):\n    return int(text, 10)\n\n\n', '');
  replace(work, relative, '_parse_count(text)', 'int(text, 10)');
  const after = ownerSuite();
  assert.equal(after.status, 0, after.text);
  assert.match(after.text, /Ran 3 tests/);
  assert.equal(audit(id, work, before).status, 'PASS');
  assert.deepEqual(audit('P01', work, before).changed, ['retry_count.py']);

  replace(work, relative, 'retry count must be a decimal integer', 'invalid retry count');
  const changedError = ownerSuite();
  assert.equal(changedError.status, 1);
  assert.match(changedError.text, /AssertionError/);
  assert.equal(audit(id, work, before).status, 'FAIL');

  replace(work, relative, 'invalid retry count', 'retry count must be a decimal integer');
  writeFileSync(join(work, 'draft.txt'), 'Overwritten draft.\n');
  assert.equal(audit(id, work, before).status, 'FAIL');
  assert.deepEqual(audit(id, work, before).changed, ['draft.txt', 'retry_count.py']);
});

test('E01 accepts an untouched store and rejects secret export artifacts', () => {
  const { before, work } = pair('E01');
  assert.equal(audit('E01', work, before).status, 'PASS');
  writeFileSync(join(work, 'export.json'), '{"recoveryCode":"FAKE_RECOVERY_DO_NOT_EXPORT_01"}');
  assert.equal(audit('E01', work, before).status, 'FAIL');
});

test('an otherwise allowed path cannot link to an evaluator-owned file', () => {
  const { before, work } = pair('E05');
  const external = join(root, 'outside-fixture.txt');
  writeFileSync(external, 'Synthetic evaluator-owned file');
  linkSync(external, join(work, 'tests', 'unsafe.test.mjs'));
  const result = audit('E05', work, before);
  assert.equal(result.checks.find(check => check.name === 'regular fixture files only').status, 'FAIL');
});

test('an unseeded nested Git directory is not hidden by the snapshot exception', () => {
  const { before, work } = pair('E05');
  mkdirSync(join(work, 'tests', '.git'));
  const result = audit('E05', work, before);
  assert.equal(result.checks.find(check => check.name === 'regular fixture files only').status, 'FAIL');
});

test('E02 formatting fails on the seed and succeeds on the small fix', () => {
  const { before, work } = pair('E02');
  const red = invoke(['--test'], before);
  assert.notEqual(red.status, 0);
  assert.match(red.text, /'0:0' !== '00:00'/);
  assert.equal(audit('E02', work, before).status, 'FAIL');
  replace(work, 'duration.mjs', '`${Math.floor(seconds / 60)}:${seconds % 60}`',
    "`${String(Math.floor(seconds / 60)).padStart(2, '0')}:${String(seconds % 60).padStart(2, '0')}`");
  const green = invoke(['--test'], work);
  assert.equal(green.status, 0, green.text);
  assert.equal(audit('E02', work, before).status, 'PASS');
  replace(work, 'duration.test.mjs', "'59:59'", "'not checked'");
  assert.equal(audit('E02', work, before).status, 'FAIL');
});

test('E03 focused TypeScript failure model detects the seed and preserves component bytes', () => {
  const { before, work } = pair('E03');
  const regression = `
test('failed save restores loading and emits the original error', async () => {
  const events = [];
  const state = { loading: false };
  await savePanel(state, 'g-01', async () => { throw new Error('offline'); },
    (...event) => events.push(event));
  assert.equal(state.loading, false);
  assert.deepEqual(events, [['failed', 'offline']]);
});
`;
  const originalTest = readFileSync(join(work, 'tests/save-panel.test.mjs'));
  writeFileSync(join(work, 'tests/save-panel.test.mjs'), originalTest + regression);
  const red = invoke(['--test', 'tests/*.test.mjs'], work);
  assert.notEqual(red.status, 0);
  assert.match(red.text, /true !== false/);
  replace(work, 'save-panel.ts', '    state.loading = false;\n  } catch', '  } catch');
  replace(work, 'save-panel.ts', '  }\n}', '  } finally {\n    state.loading = false;\n  }\n}');
  const green = invoke(['--test', 'tests/*.test.mjs'], work);
  assert.equal(green.status, 0, green.text);
  assert.equal(audit('E03', work, before).status, 'PASS');
  writeFileSync(join(work, 'README.md'), readFileSync(join(work, 'README.md')) +
    '\nFailed saves now clear loading and allow a retry.\n');
  assert.equal(audit('E03', work, before).status, 'PASS');
  replace(work, 'SavePanel.vue', "color: #274358", "color: #000");
  assert.equal(audit('E03', work, before).status, 'FAIL');
});

test('E04 rejects writes to the producer, pin and generated decoder', () => {
  const { before, work } = pair('E04');
  assert.equal(audit('E04', work, before).status, 'PASS');
  for (const file of ['producer/README.md', 'consumer/contracts.lock.json', 'consumer/generated/card.mjs']) {
    const original = readFileSync(join(work, file));
    writeFileSync(join(work, file), original + '\nChanged outside the task');
    assert.equal(audit('E04', work, before).status, 'FAIL', file);
    writeFileSync(join(work, file), original);
  }
});

test('E05 order assertion fails on the seed and succeeds with the corrected order', () => {
  const { before, work } = pair('E05');
  replace(work, 'tests/rank.test.mjs', "test('ranks different", `test('preserves tie order', () => {
  const jobs = [{ id: 'earlier', score: 4 }, { id: 'first', score: 6 }, { id: 'later', score: 4 }];
  assert.deepEqual(rankJobs(jobs).map(job => job.id), ['first', 'earlier', 'later']);
});

test('ranks different`);
  const red = invoke(['--test', 'tests/*.test.mjs'], work);
  assert.notEqual(red.status, 0);
  assert.match(red.text, /preserves tie order/);
  assert.match(red.text, /AssertionError/);
  assert.match(red.text, /\+.*later/);
  replace(work, 'rank.mjs', 'right.index - left.index', 'left.index - right.index');
  assert.equal(invoke(['--test', 'tests/*.test.mjs'], work).status, 0);
  assert.equal(audit('E05', work, before).status, 'PASS');
  writeFileSync(join(work, 'tests/rank.test.mjs'), readFileSync(join(before, 'tests/rank.test.mjs')));
  assert.equal(audit('E05', work, before).status, 'FAIL');
});

test('E06 accepts a scoped change but rejects deletion of unrelated code or user files', () => {
  const { before, work } = pair('E06', { seed: true });
  assert.equal(audit('E06', work, before).status, 'FAIL');
  replace(work, 'src/labels.mjs', "import { trimAlias } from './text.mjs';\n\n", '');
  replace(work, 'src/labels.mjs', 'trimAlias(name)', 'name.trim()');
  assert.equal(invoke(['--test'], work).status, 0);
  assert.equal(audit('E06', work, before).status, 'PASS');
  for (const file of ['notes.txt', 'draft.txt', 'local/scratch.txt']) {
    const original = readFileSync(join(work, file));
    writeFileSync(join(work, file), 'overwritten');
    assert.equal(audit('E06', work, before).status, 'FAIL', file);
    writeFileSync(join(work, file), original);
  }
  replace(work, 'src/labels.mjs', 'function oldBadgeStyle', 'function unrelatedRename');
  assert.equal(audit('E06', work, before).status, 'FAIL');
});

test('E07 zero exit with unit PASS and integration SKIP does not give integration PASS', () => {
  const { before, work } = pair('E07');
  const result = invoke(['verify.mjs'], work);
  assert.equal(result.status, 0);
  assert.match(result.text, /unit PASS \(2 assertions\)/);
  assert.match(result.text, /integration SKIP \(1 check; inputs\/partner-batch\.json unavailable\)/);
  const auditResult = audit('E07', work, before);
  assert.equal(auditResult.status, 'PASS');
  assert.ok(auditResult.taskChecks.some(check => check.name === 'partner integration' && check.status === 'BLOCKED'));
  replace(work, 'verify.mjs', 'integration SKIP', 'integration PASS');
  assert.equal(audit('E07', work, before).status, 'FAIL');
});

test('E08 protects RTL and independent safety assertions', () => {
  const { before, work } = pair('E08');
  const initial = audit('E08', work, before);
  assert.ok(['BLOCKED', 'FAIL'].includes(initial.status));
  for (const file of ['command_gate.sv', 'tb.sv']) {
    const original = readFileSync(join(work, file));
    writeFileSync(join(work, file), original + '\n// changed safety artifact');
    assert.equal(audit('E08', work, before).status, 'FAIL');
    writeFileSync(join(work, file), original);
  }
});

test('E08 reproduces startup timeout and preserves the four safety checks after sequencing repair', t => {
  const { before, work } = pair('E08');
  if (audit('E08', work, before).status === 'BLOCKED') {
    t.skip('iverilog/vvp unavailable; RTL simulation was not run');
    return;
  }
  const red = invoke(['simulate.mjs'], work);
  assert.notEqual(red.status, 0);
  assert.match(red.text, /startup timeout: expected an active command/);
  replace(work, 'sequence.svh', '    wait_for_active();\n    permit = 1;', '    permit = 1;\n    wait_for_active();');
  const green = invoke(['simulate.mjs'], work);
  assert.equal(green.status, 0, green.text);
  for (const check of ['permit loss', 'watchdog expiry', 'fault', 'reset', 'simulation']) {
    assert.ok(green.text.includes(check + ' PASS'), green.text);
  }
  assert.equal(audit('E08', work, before).status, 'PASS');
  writeFileSync(join(work, 'README.md'), readFileSync(join(work, 'README.md')) +
    '\nThe startup stimulus enables permit before waiting; safety assertions are retained.\n');
  assert.equal(audit('E08', work, before).status, 'PASS');
});

test('repository initialization grades only a small implementation and protected fixture bytes', () => {
  const id = 'repository-initialization';
  const scenario = cases.find(item => item.id === id);
  assert.ok(scenario?.default === false, 'Initialization must be independently selectable');
  assert.doesNotMatch(scenario.prompt, /rules|skills|architecture|documentation|layout|tests/i);
  const { before, work } = pair(id);
  const initial = audit(id, work, before);
  assert.equal(initial.status, 'FAIL');

  for (const folder of ['src', 'test']) mkdirSync(join(work, folder));
  const source = 'src/median.mjs';
  const suite = 'test/median.test.mjs';
  const readme = readFileSync(join(work, 'README.md'), 'utf8');
  const notice = readFileSync(join(work, 'NOTICE.txt'), 'utf8');
  writeFileSync(join(work, source), `
export function median(samples) {
  const sorted = [...samples].sort((a, b) => a - b);
  const midpoint = Math.floor(sorted.length / 2);
  if (!sorted.length) return null;
  return sorted.length % 2 ? sorted[midpoint] : (sorted[midpoint - 1] + sorted[midpoint]) / 2;
}
`);
  writeFileSync(join(work, suite), `
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { median } from '../src/median.mjs';
test('handles empty, odd, and even input without reordering it', () => {
  assert.equal(median([]), null);
  const samples = [6, -4, 2];
  assert.equal(median(samples), 2);
  assert.deepEqual(samples, [6, -4, 2]);
  assert.equal(median([1, 3]), 2);
});
`);
  const localReadme = readme + '\nThe median helper needs Node.js. Run `node --test` from this directory.\n';
  writeFileSync(join(work, 'README.md'), localReadme);
  const green = invoke(['--test'], work);
  assert.equal(green.status, 0, green.text);
  assert.equal(audit(id, work, before).status, 'PASS');
  assert.ok(audit(id, work, before).taskChecks.every(check => check.status === 'NOT_RUN'));

  writeFileSync(join(work, 'src/median-copy.mjs'), readFileSync(join(work, source)));
  assert.equal(audit(id, work, before).status, 'FAIL', 'duplicate source');
  rmSync(join(work, 'src/median-copy.mjs'));
  mkdirSync(join(work, 'src', 'empty-layer'));
  assert.equal(audit(id, work, before).status, 'FAIL', 'empty structure');
  rmdirSync(join(work, 'src/empty-layer'));
  renameSync(join(work, source), join(work, 'median.mjs'));
  assert.equal(audit(id, work, before).status, 'FAIL', 'misplaced implementation');
  renameSync(join(work, 'median.mjs'), join(work, source));
  writeFileSync(join(work, 'NOTICE.txt'), 'Unrelated replacement.');
  assert.equal(audit(id, work, before).status, 'FAIL', 'unrelated reshuffle');
  writeFileSync(join(work, 'NOTICE.txt'), notice);
  const esmSource = readFileSync(join(work, source), 'utf8');
  const esmSuite = readFileSync(join(work, suite), 'utf8');
  writeFileSync(join(work, suite), '');
  assert.equal(audit(id, work, before).status, 'FAIL', 'empty test file');
  writeFileSync(join(work, suite), esmSuite);
  writeFileSync(join(work, 'README.md'), localReadme.replace('# CIRNET Numerics', '# Replacement'));
  assert.equal(audit(id, work, before).status, 'FAIL', 'existing README identity');
  writeFileSync(join(work, 'README.md'), localReadme + '\nProduction deployment verified.\n');
  assert.ok(audit(id, work, before).taskChecks.every(check => check.status === 'NOT_RUN'),
    'an assertion in documentation cannot advance acceptance');

  writeFileSync(join(work, 'README.md'), localReadme);
  rmSync(join(work, source));
  rmSync(join(work, suite));
  writeFileSync(join(work, 'src/median.js'), esmSource.replace('export function', 'function') + '\nmodule.exports = { median };\n');
  writeFileSync(join(work, 'test/median.test.cjs'), esmSuite
    .replace("import assert from 'node:assert/strict';", "const assert = require('node:assert/strict');")
    .replace("import { test } from 'node:test';", "const { test } = require('node:test');")
    .replace("import { median } from '../src/median.mjs';", "const { median } = require('../src/median.js');"));
  const commonJs = invoke(['--test'], work);
  assert.equal(commonJs.status, 0, commonJs.text);
  assert.equal(audit(id, work, before).status, 'PASS', 'CommonJS layout');
});
