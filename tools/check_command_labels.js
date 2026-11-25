// Checks the pure label/summary/approval helpers of RFIX/app.html in node.
// The block between the "pure helpers" markers runs without Archicad: the test
// supplies LABELS, LANG, GLOSS, t and SESSION_APPROVED as its free variables.
//
//   node tools/check_command_labels.js
//
// Exit code 1 on a failed case, so it can gate a build.

const fs = require('fs');
const path = require('path');

const HTML = path.join(__dirname, '..', 'RFIX', 'app.html');
const START = '// --- command labels: pure helpers';
const END = '// --- end command labels: pure helpers';

const source = fs.readFileSync(HTML, 'utf8');
const from = source.indexOf(START);
const to = source.indexOf(END);
if (from < 0 || to < 0 || to < from) {
  console.error('markers not found in RFIX/app.html — the block was moved or renamed');
  process.exit(1);
}
const body = source.slice(from, to);

const STRINGS = {
  ru: { sumPoints: 'точек: {n}', sumElements: 'элементов: {n}',
        riskRead: 'чтение', riskWrite: 'изменяет модель', riskDelete: 'удаляет элементы',
        riskInteractive: 'ждёт вашего ответа' },
  en: { sumPoints: 'points: {n}', sumElements: 'elements: {n}',
        riskRead: 'read-only', riskWrite: 'changes the model', riskDelete: 'deletes elements',
        riskInteractive: 'waits for your answer' },
};

const GLOSS = {
  terms: [
    { en: 'wall', ru: ['стена', 'стены'], en2: 'wall' },
    { en: 'dimension', ru: ['размер', 'размеры'] },
  ],
};

function makeEnv(lang, labels, approved) {
  const t = (key) => (STRINGS[lang] || STRINGS.en)[key] || key;
  const factory = new Function(
    'LABELS', 'LANG', 'GLOSS', 't', 'SESSION_APPROVED',
    body + `
    return { commandLabel, commandRisk, commandGroup, paramSummary, commandArity,
             needsApproval, humanizeCommandName, nounPlural };`
  );
  return factory(labels, lang, GLOSS, t, approved || new Set());
}

const LABELS = {
  labels: {
    CreateAssociativeDimensions: { group: 'Element Commands', risk: 'write',
      en: 'Create associative dimensions', ru: 'Создать размеры по привязкам',
      es: 'Crear cotas asociativas', de: 'Assoziative Bemaßung erstellen' },
    DeleteElements: { group: 'Element Commands', risk: 'delete',
      en: 'Delete elements', ru: 'Удалить элементы', es: 'Eliminar elementos', de: 'Elemente löschen' },
  },
  groups: { 'Element Commands': { en: 'Element Commands', ru: 'Команды элементов',
                                  es: 'Comandos de elementos', de: 'Elementbefehle' } },
};

const ru = makeEnv('ru', LABELS);
const en = makeEnv('en', LABELS);

const cases = [];
function check(name, actual, expected) {
  cases.push({ name, ok: JSON.stringify(actual) === JSON.stringify(expected), actual, expected });
}

// --- labels -----------------------------------------------------------------
check('label from catalog (ru)', ru.commandLabel('CreateAssociativeDimensions'), 'Создать размеры по привязкам');
check('label from catalog (en)', en.commandLabel('DeleteElements'), 'Delete elements');
check('label falls back to en', ru.commandLabel('UnknownCmd'), 'Unknown Cmd');
check('label unknown command stays readable', ru.commandLabel('SetDetailsOfElements'), 'Set Details of Elements');
check('group translated', ru.commandGroup('DeleteElements'), 'Команды элементов');
check('group empty for unknown', ru.commandGroup('Nope'), '');

// --- risk -------------------------------------------------------------------
check('risk delete', ru.commandRisk('DeleteElements'), 'delete');
check('risk delete by prefix', ru.commandRisk('RemoveElementTrims'), 'delete');
check('risk read', ru.commandRisk('GetWalls'), 'read');
check('risk write', ru.commandRisk('ModifyWalls'), 'write');
check('risk interactive', ru.commandRisk('GetPointFromUser'), 'interactive');

// --- summaries ---------------------------------------------------------------
check('summary counts walls', ru.paramSummary('CreateWalls', { wallsData: [{}, {}, {}] }), 'стены: 3');
check('summary counts dimensions and points',
  ru.paramSummary('CreateAssociativeDimensions', {
    dimensionsData: [{ witnessPoints: [{}, {}] }, { witnessPoints: [{}] }],
  }), 'размеры: 2 · точек: 3');
check('summary empty for scalars', ru.paramSummary('SetZoom', { zoom: 2 }), '');
check('summary empty without params', ru.paramSummary('DeleteElements', null), '');
check('noun plural ru', ru.nounPlural('wall'), 'стены');

// --- approval policy ---------------------------------------------------------
check('asks for any delete', ru.needsApproval('DeleteElements', { elementIds: [1] }), true);
check('no ask for small create', ru.needsApproval('CreateWalls', { wallsData: [1, 2, 3] }), false);
check('asks for bulk modify', ru.needsApproval('ModifyWalls', { wallsData: new Array(12) }), true);
check('no ask for small modify', ru.needsApproval('ModifyWalls', { wallsData: new Array(4) }), false);
check('no ask for reads', ru.needsApproval('GetWalls', {}), false);
check('arity counts the longest array',
  ru.commandArity('X', { a: [1, 2], b: [1, 2, 3, 4] }), 4);

const approved = new Set(['DeleteElements']);
check('session approval disables the card',
  makeEnv('ru', LABELS, approved).needsApproval('DeleteElements', { elementIds: [1] }), false);

// --- real catalog, when the generated files are present ----------------------
const LABELS_PATH = path.join(__dirname, '..', 'catalog', 'labels.json');
const GLOSS_PATH = path.join(__dirname, '..', 'catalog', 'glossary.json');
if (fs.existsSync(LABELS_PATH) && fs.existsSync(GLOSS_PATH)) {
  const realLabels = JSON.parse(fs.readFileSync(LABELS_PATH, 'utf8'));
  const realGloss = JSON.parse(fs.readFileSync(GLOSS_PATH, 'utf8'));
  const real = new Function('LABELS', 'LANG', 'GLOSS', 't', 'SESSION_APPROVED',
    body + '; return { commandLabel, paramSummary, needsApproval };'
  )(realLabels, 'ru', realGloss, (k) => (STRINGS.ru[k] || k), new Set());

  check('real catalog: dimensions label', real.commandLabel('CreateAssociativeDimensions'),
    'Создать ассоциативные размеры');
  check('real catalog: the dimension chain that was approved',
    real.paramSummary('CreateAssociativeDimensions', {
      dimensionsData: [{
        appearance: 'Linear',
        referencePoint: { x: 644, y: -1238.375897061 },
        direction: { x: 0, y: 1 },
        witnessPoints: [
          { elementId: { guid: 'DD1F6251-124F-4E0A-ADC2-BCEEC49F9F23' }, inIndex: 11 },
          { elementId: { guid: 'DD1F6251-124F-4E0A-ADC2-BCEEC49F9F23' }, inIndex: 21 },
        ],
      }],
    }), 'размеры: 1 · точек: 2');
  check('real catalog: delete asks', real.needsApproval('DeleteElements', { elementIds: [1, 2, 3] }), true);
  check('real catalog: small create does not ask',
    real.needsApproval('CreateWalls', { wallsData: [{}, {}] }), false);
  check('real catalog: no label is left as a raw name',
    Object.keys(realLabels.labels).filter((n) => realLabels.labels[n].ru === n).length, 0);
} else {
  console.log('catalog/labels.json is not generated yet — skipped the real-catalog cases');
}

// --- report -----------------------------------------------------------------
let failed = 0;
for (const item of cases) {
  if (item.ok) continue;
  failed += 1;
  console.error('FAIL ' + item.name + '\n  expected: ' + JSON.stringify(item.expected) +
                '\n  actual:   ' + JSON.stringify(item.actual));
}
console.log((cases.length - failed) + '/' + cases.length + ' label checks passed');
process.exit(failed ? 1 : 0);
