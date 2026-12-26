import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { relative, join, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { test } from 'node:test';

const source = path => new URL(`../../${path}`, import.meta.url);
const read = path => readFileSync(source(path), 'utf8');
const refactoring = 'skills/cirnet-refactoring/SKILL.md';
const profile = read('profiles/default/knowledge.tsv').split(/\r?\n/)
  .filter(row => row && !row.startsWith('#')).map(row => row.split('\t'));
const [, primary, translation] = profile.find(([key]) => key === 'languages');
const kinds = new Map(profile.filter(([key]) => key === 'kind').map(([, id, root]) => [id, root]));
const requiredSkills = profile.filter(([key]) => key === 'default-skill').map(([, id]) => id);
const markdown = root => readdirSync(source(root), { recursive: true, withFileTypes: true })
  .filter(entry => entry.isFile() && /\.md$/i.test(entry.name))
  .map(entry => relative(fileURLToPath(source(root)), join(entry.parentPath, entry.name)).split(sep).join('/')).sort();
const skillNames = lang => readdirSync(source(`${lang}/${kinds.get('skills')}`), { withFileTypes: true })
  .filter(entry => entry.isDirectory() && existsSync(source(`${lang}/${kinds.get('skills')}/${entry.name}/SKILL.md`)))
  .map(entry => entry.name).sort();

test('Vietnamese footer identifies the exact English source bytes', () => {
  const pairs = markdown(primary);
  assert.ok(pairs.length);
  assert.deepEqual(markdown(translation), pairs);
  for (const path of pairs) {
    const digest = createHash('sha256').update(readFileSync(source(`${primary}/${path}`))).digest('hex');
    assert.ok(read(`${translation}/${path}`).endsWith(
      `<!-- source: ${primary}/${path} -->\n<!-- source-sha256: ${digest} -->\n`,
    ), path);
  }
});

test('both languages expose the required Skills through matching fallback indexes', () => {
  const skills = skillNames(primary);
  assert.ok(skills.length && requiredSkills.length);
  assert.equal(new Set(requiredSkills).size, requiredSkills.length);
  for (const name of requiredSkills) assert.ok(skills.includes(name), name);
  assert.deepEqual(skillNames(translation), skills);
  for (const lang of [primary, translation]) {
    const root = lang + '/' + kinds.get('skills');
    assert.ok(read(root + '/README.md').includes('SKILL.md'));
    const discovered = markdown(root).filter(file => /^[^/]+\/SKILL\.md$/.test(file));
    assert.deepEqual(discovered, skills.map(name => name + '/SKILL.md').sort());
    for (const path of discovered) assert.ok(read(root + '/' + path).startsWith('---\n'));
  }
});

test('all discovered Skills have distinct selection metadata in both languages', () => {
  for (const lang of [primary, translation]) {
    const descriptions = new Set();
    for (const name of skillNames(lang)) {
      const path = `${lang}/${kinds.get('skills')}/${name}/SKILL.md`;
      const frontmatter = read(path).match(/^---\n([\s\S]*?)\n---(?:\n|$)/);
      assert.ok(frontmatter, `${path}: missing frontmatter`);
      const field = key => {
        const values = [...frontmatter[1].matchAll(new RegExp(`^${key}:[ \\t]*(.*)$`, 'gm'))];
        assert.equal(values.length, 1, `${path}: expected one ${key} field`);
        return values[0][1].trim().replace(/^'(.*)'$/, '$1').trim();
      };
      assert.equal(field('name'), name, path);
      const description = field('description');
      assert.ok(description && [...description].length <= 1024, `${path}: invalid description`);
      assert.ok(!descriptions.has(description), `${path}: duplicate selection description`);
      descriptions.add(description);
    }
  }
});

test('both languages retain the complete Rules and non-prompt template inventories', () => {
  for (const id of ['rules', 'templates']) {
    const folder = kinds.get(id);
    assert.ok(folder, id);
    const inventory = lang => readdirSync(source(`${lang}/${folder}`), { recursive: true }).sort();
    const files = inventory(primary);
    assert.ok(files.length, id);
    assert.deepEqual(inventory(translation), files, id);
    assert.ok(files.every(file => !/prompts?/i.test(file)), id);
  }
  for (const lang of [primary, translation]) {
    for (const guide of ['docs/context.md', 'docs/behavioral-evaluation.md']) {
      assert.match(read(`${lang}/${guide}`), /model-compatibility\.md/);
    }
  }
});

test('refactoring preserves contracted error behavior and reports incidental diagnostics', () => {
  const skill = read(`${primary}/${refactoring}`);
  assert.match(skill, /Preserve error types, codes and documented message text/);
  assert.match(skill, /Report incidental runtime diagnostic wording changes without expanding the edit/);
});

test('refactoring checks the separators left behind by a removed declaration', () => {
  const skill = read(`${primary}/${refactoring}`);
  assert.match(skill, /remove the blank separator that belonged only to the declaration/);
  assert.match(skill, /review the scoped diff including whitespace/i);
});
