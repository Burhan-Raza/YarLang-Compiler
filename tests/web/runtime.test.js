// Tests for the in-browser runtime. Run with: node --test tests/web/runtime.test.js
const test = require('node:test');
const assert = require('node:assert');
const fs = require('node:fs');
const path = require('node:path');

const root = path.join(__dirname, '..', '..');
const source = fs.readFileSync(path.join(root, 'web', 'js', 'yaarlang_runtime.js'), 'utf8');
const YaarLangRuntime = new Function(`${source}; return YaarLangRuntime;`)();

const run = code => new YaarLangRuntime().compileAndRun(code);
const printString = text => run(`sun yaar {
    bol yaar("${text}"); // trailing comment
}
khatam yaar`);

const strings = [
    'pakka dost',
    'topi pehno',
    'my number is secret',
    'string theory',
    'bas kar yaar;',
    'a // b',
    'x /* y */ z',
];

for (const text of strings) {
    test(`prints string unchanged: ${text}`, () => {
        const result = printString(text);
        assert.strictEqual(result.success, true, result.error);
        assert.strictEqual(result.output, text);
    });
}

const validDir = path.join(root, 'tests', 'valid');
for (const file of fs.readdirSync(validDir).filter(name => name.endsWith('.yaar'))) {
    test(`runs valid program: ${file}`, () => {
        const result = run(fs.readFileSync(path.join(validDir, file), 'utf8'));
        assert.strictEqual(result.success, true, result.error);
    });
}
