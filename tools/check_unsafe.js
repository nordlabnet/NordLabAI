// Guards against teaching or shipping Tapir commands that crash Archicad 27.
// Source of truth: tools/unsafe_commands.json
//
//   node tools/check_unsafe.js
//
// Exit code 1 on a failed case.

const fs = require('fs');
const path = require('path');
const os = require('os');

const ROOT = path.join(__dirname, '..');
const UNSAFE_PATH = path.join(__dirname, 'unsafe_commands.json');
const APP_HTML = path.join(ROOT, 'RFIX', 'app.html');
const RECIPES = path.join(__dirname, 'recipes.json');
const CATALOG_RECIPES = path.join(ROOT, 'plugins', 'catalog', 'recipes.json');

const unsafeDoc = JSON.parse(fs.readFileSync(UNSAFE_PATH, 'utf8'));
const BLOCKED = (unsafeDoc.commands || []).map((c) => c.name).filter(Boolean);
if (!BLOCKED.length) {
  console.error('unsafe_commands.json has no commands');
  process.exit(1);
}

const problems = [];

function fail(msg) {
  problems.push(msg);
}

// --- app.html: Create recipe must not teach a blocked command as a step ------
const html = fs.readFileSync(APP_HTML, 'utf8');

const createStart = html.indexOf("Create: 'You are designing");
const createEnd = html.indexOf('\n};', createStart);
if (createStart < 0 || createEnd < 0) {
  fail('RFIX/app.html: Create system prompt block not found');
} else {
  const createBody = html.slice(createStart, createEnd);
  // Mentions in "Never call Redraw…" are fine; a taught call step is not:
  // {"op":"call","command":"RedrawCurrentDatabase",...}
  for (const name of BLOCKED) {
    if (createBody.includes('"command":"' + name + '"')) {
      fail('RFIX/app.html Create prompt teaches blocked step "command":"' + name + '"');
    }
  }
}

// Fallback map in app.html must list every blocked name (safety net).
for (const name of BLOCKED) {
  if (!html.includes(name)) {
    fail('RFIX/app.html does not mention blocked command ' + name + ' (fallback / prompts)');
  }
}

// --- recipes: no blocked command as a step ----------------------------------
function checkRecipes(filePath, label) {
  if (!fs.existsSync(filePath)) return;
  const doc = JSON.parse(fs.readFileSync(filePath, 'utf8'));
  for (const recipe of doc.recipes || []) {
    for (const step of recipe.steps || []) {
      if (step && step.command && BLOCKED.includes(step.command)) {
        fail(label + ' recipe "' + (recipe.id || '?') + '" uses blocked ' + step.command);
      }
    }
  }
}
checkRecipes(RECIPES, 'tools/recipes.json');
checkRecipes(CATALOG_RECIPES, 'plugins/catalog/recipes.json');

// --- live scenarios under Documents\\NordLabAI\\scenarios (not trash) -------
function scenarioRoots() {
  const homes = [];
  const oneDrive = path.join(os.homedir(), 'OneDrive', 'Документы', 'NordLabAI', 'scenarios');
  const docs = path.join(os.homedir(), 'Documents', 'NordLabAI', 'scenarios');
  if (fs.existsSync(oneDrive)) homes.push(oneDrive);
  if (fs.existsSync(docs)) homes.push(docs);
  return homes;
}

function walkScenarios(dir, out) {
  if (!fs.existsSync(dir)) return;
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      if (entry.name === 'trash' || entry.name === 'versions') continue;
      walkScenarios(full, out);
    } else if (entry.name === 'scenario.json') {
      out.push(full);
    }
  }
}

for (const root of scenarioRoots()) {
  const files = [];
  walkScenarios(root, files);
  for (const file of files) {
    let sc;
    try {
      sc = JSON.parse(fs.readFileSync(file, 'utf8'));
    } catch (e) {
      fail('unreadable scenario: ' + file + ' (' + e.message + ')');
      continue;
    }
    for (const step of sc.steps || []) {
      if (step && step.command && BLOCKED.includes(step.command)) {
        fail('scenario ' + file + ' uses blocked ' + step.command);
      }
    }
  }
}

if (problems.length) {
  console.error('check_unsafe: ' + problems.length + ' problem(s)');
  for (const p of problems) console.error('  - ' + p);
  process.exit(1);
}

console.log('check_unsafe: ok (' + BLOCKED.length + ' blocked command(s))');
