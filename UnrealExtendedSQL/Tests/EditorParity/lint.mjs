// Finds what a browser only notices when somebody presses the button. node --expose-internals lint.mjs <page.html>
// Names that nobody declares, functions and commands declared twice, and buttons without a command.
// Uses the parser that Node brings along, so nothing has to be installed.
import {createRequire} from 'node:module';
import {readFileSync} from 'node:fs';

const {parse} = createRequire(import.meta.url)('internal/deps/acorn/acorn/dist/acorn');
const BROWSER = `undefined NaN Infinity Object Array String Number Boolean Math JSON Date Map Set WeakMap WeakSet Promise Error RegExp BigInt Symbol
	Uint8Array Uint32Array DataView ArrayBuffer TextEncoder TextDecoder Blob URL URLSearchParams Worker MutationObserver ResizeObserver getComputedStyle CSS Event document window location
	localStorage indexedDB IDBKeyRange WebAssembly RangeError navigator performance console self postMessage setTimeout clearTimeout atob isNaN parseInt parseFloat innerWidth
	showDirectoryPicker arguments initSqlJs`.split(/\s+/);

const html = readFileSync(process.argv[2], 'utf8');
const start = html.lastIndexOf('<script>') + 8, source = html.slice(start, html.lastIndexOf('</script>'));
const firstLine = html.slice(0, start).split('\n').length - 1;
const tree = parse(source, {ecmaVersion: 'latest', locations: true});
const problems = [];
const report = (node, text) => problems.push(`line ${node.loc.start.line + firstLine}: ${text}`);

const children = node => Object.entries(node).filter(([k]) => !['type', 'loc', 'start', 'end'].includes(k)).flatMap(([, v]) => Array.isArray(v) ? v : [v]).filter(v => v?.type);

function bound(pattern, names) {
	if (!pattern) return;
	if (pattern.type === 'Identifier') names.push(pattern);
	else if (pattern.type === 'ObjectPattern') pattern.properties.forEach(p => bound(p.value || p.argument, names));
	else if (pattern.type === 'ArrayPattern') pattern.elements.forEach(p => bound(p, names));
	else if (pattern.type === 'AssignmentPattern') bound(pattern.left, names);
	else if (pattern.type === 'RestElement') bound(pattern.argument, names);
}

// The declarations that belong to a block, without those of inner functions and blocks.
function declared(body) {
	const names = [];
	for (const node of body) {
		if (node.type === 'VariableDeclaration') node.declarations.forEach(d => bound(d.id, names));
		if (node.type === 'FunctionDeclaration') names.push(node.id);
	}
	return names;
}

const isFunction = node => /Function/.test(node.type);

function walk(node, scopes) {
	const inside = names => [...scopes, new Set(names.map(n => n.name))];
	if (isFunction(node)) {
		const names = node.id && node.type === 'FunctionExpression' ? [node.id] : [];
		node.params.forEach(p => bound(p, names));
		const next = inside(names);
		node.params.forEach(p => walk(p, next));
		return walk(node.body, next);
	}
	if (node.type === 'BlockStatement' || node.type === 'Program') scopes = inside(declared(node.body));
	if (node.type === 'SwitchStatement') scopes = inside(declared(node.cases.flatMap(c => c.consequent)));
	if (node.type === 'ForStatement' && node.init?.type === 'VariableDeclaration') scopes = inside(declared([node.init]));
	if (/^For(In|Of)Statement$/.test(node.type) && node.left.type === 'VariableDeclaration') scopes = inside(declared([node.left]));
	if (node.type === 'CatchClause') { const names = []; bound(node.param, names); scopes = inside(names); }
	if (node.type === 'Identifier') {
		if (!scopes.some(s => s.has(node.name))) report(node, `${node.name} is not declared`);
		return undefined;
	}
	if (node.type === 'MemberExpression') { walk(node.object, scopes); return node.computed ? walk(node.property, scopes) : undefined; }
	if (node.type === 'Property' || node.type === 'PropertyDefinition') { if (node.computed) walk(node.key, scopes); return node.value ? walk(node.value, scopes) : undefined; }
	if (node.type === 'LabeledStatement') return walk(node.body, scopes);
	if (/^(Break|Continue)Statement$/.test(node.type)) return undefined;
	for (const child of children(node)) walk(child, scopes);
	return undefined;
}

walk(tree, [new Set(BROWSER)]);

const seen = new Map();
for (const name of declared(tree.body)) {
	if (seen.has(name.name)) report(name, `${name.name} is already declared in line ${seen.get(name.name) + firstLine}`);
	seen.set(name.name, name.loc.start.line);
}

// Commands: keys of Object.assign(commands, {...}), and the names that the older dispatchers compare or switch on.
const known = new Set(), prefixes = [], pressed = [];
(function find(node) {
	if (node.type === 'CallExpression' && node.callee.type === 'MemberExpression' && node.callee.property.name === 'assign' && node.arguments[0]?.name === 'commands')
		for (const p of node.arguments[1].properties) {
			const name = p.key.name || p.key.value;
			if (known.has(name)) report(p, `The command ${name} is registered twice`);
			known.add(name);
		}
	children(node).forEach(find);
})(tree);
(function find(node) {
	const text = n => n?.type === 'Literal' && typeof n.value === 'string' ? n.value : n?.type === 'BinaryExpression' ? text(n.left) : null;
	if (node.type === 'SwitchCase' && text(node.test)) known.add(text(node.test));
	if (node.type === 'BinaryExpression' && node.operator === '===') for (const side of [node.left, node.right]) if (side.type === 'Literal') known.add(side.value);
	// name.startsWith('dbSchema') answers a whole family. Shorter prefixes would hide a missing command.
	if (node.type === 'CallExpression' && node.callee.type === 'MemberExpression' && node.callee.property.name === 'startsWith' && text(node.arguments[0])?.length > 5) prefixes.push(text(node.arguments[0]));
	if (node.type === 'CallExpression' && node.callee.type === 'MemberExpression' && node.callee.property.name === 'includes' && node.callee.object.type === 'ArrayExpression')
		node.callee.object.elements.forEach(e => known.add(e?.value));
	// A button that says needsUnreal is always disabled here.
	if (node.type === 'CallExpression' && ['btn', 'modalBtns'].includes(node.callee.name) && text(node.arguments[0]) && !node.arguments.some(a => a.name === 'needsUnreal')) pressed.push([node, text(node.arguments[0])]);
	children(node).forEach(find);
})(tree);
for (const [node, command] of pressed) if (!known.has(command.split(':')[0]) && !prefixes.some(p => command.startsWith(p))) report(node, `No command answers to ${command}`);

console.log(problems.join('\n') || `${seen.size} names, ${known.size} commands and ${pressed.length} buttons are fine`);
process.exitCode = problems.length ? 1 : 0;
