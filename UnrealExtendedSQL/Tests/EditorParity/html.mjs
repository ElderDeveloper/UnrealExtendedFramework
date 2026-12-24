// Runs a step file in Documents/UnrealExtendedSQLEditor.html: real clicks and real input in a headless browser.
//
//   node html.mjs <page.html> <steps.json> <out folder> [--size 1600x960] [--project <folder>] [--files <folder>] [--browser chrome]
//
// --project opens a project folder instead of the page's own sample. --files writes the published files at the end.
// <out>/result.json has one entry per step: the step, its controls and visible tables ("grids") after "list", the message and any error.
// ESQLWindowDriver in the Unreal editor runs the same step files and writes the same result.
//
// Steps: {"click": id}  {"click": id, "double": true}  {"type": text, "into": id}  {"pick": value or text, "into": id}
// {"key": "Ctrl+Z"}  {"file": path beside the step file, "into": "#databaseFile"} answers a file dialog. Each may add "wait": ms, "list": true, "shot": name.
// {"click": id, "file": path} answers the dialog that the click opens. {"disk": {"path", "from", "to"}} changes a file of the project, as another person would.
// A step ends when all work has ended. "busy": true goes on after "wait" while something still runs, for example to cancel it.
// {"eval": script} and {"reload": true} only work here. Everything the page downloads is in <out>/exports.
import {spawn} from 'node:child_process';
import {existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {basename, dirname, join, resolve} from 'node:path';
import {pathToFileURL} from 'node:url';

const BROWSERS = [
	'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
	'C:/Program Files/Microsoft/Edge/Application/msedge.exe',
	'C:/Program Files/Google/Chrome/Application/chrome.exe',
];
const KEYS = {Enter: 13, Escape: 27, Delete: 46, ArrowDown: 40, ArrowUp: 38, ArrowLeft: 37, ArrowRight: 39, Tab: 9, Backspace: 8};
const pause = ms => new Promise(ok => setTimeout(ok, ms));

function options(args) {
	const found = {plain: []};
	for (let i = 0; i < args.length; i++) if (args[i].startsWith('--')) found[args[i].slice(2)] = args[++i]; else found.plain.push(args[i]);
	return found;
}

function readProject(folder) {
	const files = {};
	const walk = (at, prefix) => {
		for (const entry of readdirSync(at, {withFileTypes: true})) {
			if (entry.isDirectory()) walk(join(at, entry.name), prefix + entry.name + '/');
			else if (/\.(sql|json)$/.test(entry.name)) files[prefix + entry.name] = readFileSync(join(at, entry.name), 'utf8').replace(/\r\n/g, '\n');
		}
	};
	walk(folder, '');
	return files;
}

// One page over the browser's debugging protocol.
class Page {
	constructor(socket) {
		this.socket = socket;
		this.next = 0;
		this.waiting = new Map();
		this.problems = [];
		this.downloads = new Set();
		socket.onmessage = ({data}) => this.receive(JSON.parse(data));
	}
	receive(m) {
		if (m.id) {
			const [ok, no] = this.waiting.get(m.id);
			this.waiting.delete(m.id);
			if (m.error) no(Error(m.error.message)); else ok(m.result);
		} else if (m.method === 'Runtime.exceptionThrown') {
			const d = m.params.exceptionDetails;
			this.problems.push(`${d.exception?.description || d.text} (line ${d.lineNumber + 1})`);
		} else if (m.method === 'Page.javascriptDialogOpening') this.send('Page.handleJavaScriptDialog', {accept: true});
		else if (m.method === 'Page.downloadWillBegin') this.downloads.add(m.params.guid);
		else if (m.method === 'Page.downloadProgress' && m.params.state !== 'inProgress') this.downloads.delete(m.params.guid);
		else if (m.method === 'Page.fileChooserOpened' && this.file) this.send('DOM.setFileInputFiles', {files: [this.file], backendNodeId: m.params.backendNodeId});
	}
	send(method, params = {}) {
		return new Promise((ok, no) => {
			this.waiting.set(++this.next, [ok, no]);
			this.socket.send(JSON.stringify({id: this.next, method, params}));
		});
	}
	async run(expression) {
		const r = await this.send('Runtime.evaluate', {expression, awaitPromise: true, returnByValue: true});
		if (r.exceptionDetails) throw Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);
		return r.result.value;
	}
	call(fn, ...args) {
		return this.run(`(${fn})(${args.map(a => JSON.stringify(a)).join(',')})`);
	}
}

async function open(size, given, wanted = '') {
	const browser = BROWSERS.find(b => existsSync(b) && b.includes(wanted));
	if (!browser) throw Error('Needs Edge or Chrome');
	const profile = mkdtempSync(join(tmpdir(), 'esql-html-'));
	const child = spawn(browser, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`, `--window-size=${size}`,
		'--force-device-scale-factor=1', '--no-first-run', '--no-default-browser-check', '--disable-extensions', 'about:blank'], {stdio: ['ignore', 'ignore', 'pipe']});
	const close = async () => {
		child.kill();
		// The browser's other processes hold the profile for a while, on a busy PC for many seconds. It can hold a whole project.
		for (let i = 0; i < 200 && existsSync(profile); i++) {
			await pause(150);
			try { rmSync(profile, {recursive: true, force: true}); } catch { /* The browser still closes its files. */ }
		}
	};
	try {
		const address = await new Promise((ok, no) => {
			let text = '';
			child.stderr.on('data', d => { const m = (text += d).match(/ws:\/\/\S+/); if (m) ok(m[0]); });
			child.on('exit', code => no(Error(`The browser ended with ${code}`)));
			setTimeout(() => no(Error('The browser did not start')), 20000);
		});
		const targets = await (await fetch(`http://${new URL(address).host}/json`)).json();
		const socket = new WebSocket(targets.find(t => t.type === 'page').webSocketDebuggerUrl);
		await new Promise((ok, no) => { socket.onopen = ok; socket.onerror = () => no(Error('No connection to the browser')); });
		const page = new Page(socket);
		await page.send('Page.enable');
		await page.send('Runtime.enable');
		await page.send('Emulation.setDeviceMetricsOverride', {width: size[0], height: size[1], deviceScaleFactor: 1, mobile: false});
		// A clipboard of its own. The real one belongs to whoever sits at this PC.
		await page.send('Page.addScriptToEvaluateOnNewDocument', {source: `{let board='';Object.defineProperty(navigator,'clipboard',{value:{writeText:async text=>{board=String(text)},readText:async()=>board}})}`});
		// Only the first page gets the project. After a reload the page opens what it has saved itself.
		if (given) await page.send('Page.addScriptToEvaluateOnNewDocument', {source: `if(!sessionStorage.esqlGiven){sessionStorage.esqlGiven=1;window.esqlStart=${JSON.stringify(given)}}`});
		return {page, close: () => { socket.close(); return close(); }};
	} catch (error) {
		await close();
		throw error;
	}
}

// Runs in the page. The name of a control is its command, its data mark or its id. The Unreal window uses the same names.
function helpers() {
	const marks = ['act', 'vq', 'vq-all', 'proj', 'param', 'bind', 'bp', 'record', 'null', 'kind', 'entry', 'spec', 'sort', 'allowed', 'net-map', 'net-column', 'net-enable', 'net-path',
		'net-grant', 'net-parent', 'net-fold', 'net-format', 'net-version', 'show', 'suggest', 'row', 'db-col', 'index-col', 'grip'];
	const nameOf = e => {
		const row = e.dataset.spec ? ':' + e.closest('[data-idx]').dataset.idx : e.dataset.bp && e.closest('[data-source]') ? ':' + e.closest('[data-source]').dataset.source : e.dataset.dbCol ? ':' + e.closest('tr').sectionRowIndex : '';
		for (const m of marks) {
			const v = e.getAttribute('data-' + m);
			if (v !== null) return m === 'act' ? v : m + (v ? ':' + v : '') + row;
		}
		return e.id ? '#' + e.id : '';
	};
	const text = e => (e.innerText ?? e.textContent ?? '').replace(/\s+/g, ' ').trim();
	const seen = e => { const r = e.getBoundingClientRect(); return r.width > 0 && r.height > 0 && getComputedStyle(e).visibility !== 'hidden'; };
	const places = [['dialog', 'modal'], ['#title', 'title'], ['#actions', 'toolbar'], ['.tabs', 'tabs'], ['#explorer', 'explorer'], ['#inspector', 'details'], ['footer', 'status'],
		['.tools', 'work.tools'], ['.foot', 'work.foot']];
	const area = e => places.find(([where]) => e.closest(where))?.[1] || 'work';
	const kinds = {a: 'link', textarea: 'text', select: 'select', summary: 'section', button: 'button'};
	const kindOf = e => e.tagName === 'INPUT' ? e.type === 'checkbox' ? 'check' : 'input' : kinds[e.tagName.toLowerCase()] || 'item';
	const dialog = document.getElementById('modal');
	const describe = e => {
		const kind = kindOf(e), typed = ['input', 'text', 'check'].includes(kind);
		const o = {area: area(e), kind, id: nameOf(e), label: typed || kind === 'select' ? e.getAttribute('aria-label') || (typed && e.placeholder) || text(e.closest('label') || {}) : text(e) || e.getAttribute('aria-label') || e.title || ''};
		if (e.disabled) o.disabled = true;
		if (kind === 'check') o.value = e.checked;
		else if (typed || kind === 'select') o.value = e.value;
		if (kind === 'select') o.options = [...e.options].map(x => x.text);
		if (e.title && e.title !== o.label) o.tip = e.title;
		return o;
	};
	window.__esql = {
		list: () => [...(dialog.open ? dialog : document).querySelectorAll('button,a[href],input,select,textarea,[data-act],th[data-sort],summary')].filter(seen).map(describe),
		find(name) {
			const all = [...(dialog.open ? dialog : document).querySelectorAll('*')].filter(e => nameOf(e) === name);
			const hit = all.find(seen) || (name[0] === '#' ? document.querySelector(name) : null);
			if (!hit) throw Error('No control ' + name);
			return hit;
		},
		// The text of every visible table, at most 200 rows. A picture without words has none.
		grids() {
			// Inputs and buttons in a table are compared as controls.
			const cell = td => td.querySelector('input,select,textarea') ? '' : text(td) || [...td.querySelectorAll('[aria-label]:not(button)')].map(e => e.getAttribute('aria-label')).join(' ');
			return [...(dialog.open ? dialog : document.getElementById('work')).querySelectorAll('table.data')].filter(seen).map(table => ({
				columns: [...table.tHead.rows[0].cells].filter(seen).map(text),
				rows: [...table.tBodies[0].rows].slice(0, 200).map(row => [...row.cells].filter(seen).map(cell)),
			}));
		},
		// The plain text of each part of the page. Inputs and tables are compared on their own.
		texts() {
			const result = {}, roots = dialog.open ? [['dialog', 'modal']] : [...places.filter(([, name]) => !name.startsWith('work.')), ['#work', 'work']];
			for (const [where, name] of roots) {
				const root = document.querySelector(where), parts = [];
				const visit = e => {
					if (e.nodeType === Node.TEXT_NODE) { if (e.data.trim()) parts.push(e.data); return; }
					if (e.nodeType !== Node.ELEMENT_NODE || e.matches('script,style,svg,select,textarea,input,table.data,[aria-hidden=true]')) return;
					// A folded section still has its text, but nobody sees it.
					const inside = e.matches('details:not([open])') ? e.querySelectorAll(':scope > summary') : e.childNodes;
					if (e.getClientRects().length || getComputedStyle(e).display === 'contents') for (const child of inside) visit(child);
				};
				if (root && seen(root)) visit(root);
				if (parts.length) result[name] = parts.join(' ').replace(/\s+/g, ' ').trim();
			}
			return result;
		},
		message() {
			const line = document.getElementById('message'), toast = document.getElementById('toast');
			return dialog.open && line && !line.hidden && line.textContent || !toast.hidden && toast.textContent || '';
		},
		// A message stays for seconds. Each step reports only its own.
		quiet() { document.getElementById('toast').hidden = true; stalls.length = 0; },
		// The longest time that the page could not answer. The browser reports 50 ms and more.
		blocked() { return Math.round(Math.max(0, ...stalls)); },
	};
	const stalls = [];
	new PerformanceObserver(list => stalls.push(...list.getEntries().map(e => e.duration))).observe({type: 'longtask'});
}

async function settle(page, ms, busy) {
	await pause(ms);
	if (busy) return;
	for (let i = 0; i < 300 && await page.run('window.esqlProject?.busy()'); i++) await pause(50);
	await page.run('window.esqlProject?.saved()');
}

async function press(page, name) {
	const [key, ...mods] = name.split('+').reverse();
	const event = {key: key.length === 1 && !mods.includes('Shift') ? key.toLowerCase() : key, code: key.length === 1 ? 'Key' + key.toUpperCase() : key, windowsVirtualKeyCode: KEYS[key] || key.toUpperCase().charCodeAt(0),
		modifiers: (mods.includes('Alt') ? 1 : 0) + (mods.includes('Ctrl') ? 2 : 0) + (mods.includes('Shift') ? 8 : 0)};
	await page.send('Input.dispatchKeyEvent', {type: 'keyDown', ...event, ...(key === 'Enter' ? {text: '\r'} : {})});
	await page.send('Input.dispatchKeyEvent', {type: 'keyUp', ...event});
}

async function click(page, name, count, by) {
	const at = await page.call(id => {
		const e = window.__esql.find(id);
		if (e.disabled) throw Error(id + ' is disabled' + (e.title ? ': ' + e.title : ''));
		let top;
		for (const block of ['nearest', 'center']) { // A fixed head or foot can lie over the nearest place.
			e.scrollIntoView({block, inline: 'nearest'});
			// The middle of what is to be seen. A long row goes on behind the edge of its table.
			let {left, top: above, right, bottom} = e.getBoundingClientRect();
			for (let box = e.parentElement; box && getComputedStyle(e).position !== 'fixed'; box = box.parentElement) {
				if (getComputedStyle(box).overflow === 'visible') continue;
				const r = box.getBoundingClientRect();
				[left, above, right, bottom] = [Math.max(left, r.left), Math.max(above, r.top), Math.min(right, r.right), Math.min(bottom, r.bottom)];
			}
			const x = (left + right) / 2, y = (above + bottom) / 2;
			top = document.elementFromPoint(x, y);
			if (!top || e.contains(top) || top.contains(e)) return [x, y];
		}
		throw Error(id + ' is covered by ' + (top.id || top.className || top.tagName));
	}, name);
	if (by) {
		const go = (type, part) => page.send('Input.dispatchMouseEvent', {type, x: at[0] + by[0] * part, y: at[1] + by[1] * part, button: 'left', buttons: type === 'mouseReleased' ? 0 : 1, clickCount: 1});
		await page.send('Input.dispatchMouseEvent', {type: 'mouseMoved', x: at[0], y: at[1], button: 'none'});
		await go('mousePressed', 0);
		for (let n = 1; n <= 4; n++) await go('mouseMoved', n / 4);
		return go('mouseReleased', 1);
	}
	for (let n = 1; n <= count; n++) for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased'])
		await page.send('Input.dispatchMouseEvent', {type, x: at[0], y: at[1], button: type === 'mouseMoved' ? 'none' : 'left', clickCount: n});
}

async function perform(page, step, folder) {
	page.file = step.click && step.file && resolve(folder, step.file);
	if (step.disk) await page.call(({path, from, to}) => {
		const files = window.esqlProject.disk();
		if (!files?.[path]?.includes(from)) throw Error('The file does not hold this text: ' + path);
		files[path] = files[path].replaceAll(from, to);
	}, step.disk);
	if (step.file && step.into) {
		const {result} = await page.send('Runtime.evaluate', {expression: `document.querySelector(${JSON.stringify(step.into)})`});
		await page.send('DOM.setFileInputFiles', {files: [].concat(step.file).map(f => resolve(folder, f)), objectId: result.objectId});
		return undefined;
	}
	if (step.reload) return start(page, () => page.send('Page.reload'));
	if (step.click) await click(page, step.click, step.double ? 2 : 1);
	if (step.drag) await click(page, step.drag, 1, step.by);
	if (step.type !== undefined && !step.file) {
		await page.call(id => { const e = window.__esql.find(id); if (e.disabled) throw Error(id + ' is disabled'); if (!e.matches('input:not([type=checkbox]),textarea')) throw Error(id + ' takes no text'); e.focus(); e.select?.(); }, step.into);
		if (step.type === '') await press(page, 'Delete');
		else await page.send('Input.insertText', {text: step.type});
		await page.run("document.activeElement.dispatchEvent(new Event('change', {bubbles: true}))");
	}
	if (step.pick !== undefined) await page.call((id, wanted) => {
		const e = window.__esql.find(id), o = [...e.options].find(x => x.value === wanted || x.text === wanted);
		if (e.disabled) throw Error(id + ' is disabled');
		if (!o) throw Error('No choice ' + wanted + ' in ' + id);
		e.focus();
		e.value = o.value;
		for (const type of ['input', 'change']) e.dispatchEvent(new Event(type, {bubbles: true}));
	}, step.into, step.pick);
	if (step.key) await press(page, step.key);
	return step.eval ? page.run(step.eval) : undefined;
}

async function start(page, open) {
	await page.run('window.esqlOld = true');
	await open();
	for (let i = 0; i < 300; i++) {
		await pause(50);
		if (await page.run("!window.esqlOld && document.readyState === 'complete' && !!window.esqlProject && !!document.querySelector('.tabs button')").catch(() => false)) break;
		if (i === 299) throw Error(['The page did not start.', await page.run("document.getElementById('toast')?.textContent || ''"), ...page.problems].join('\n'));
	}
	await page.call(helpers);
	await settle(page, 200);
}

async function main() {
	const o = options(process.argv.slice(2)), [file, stepFile, out] = o.plain;
	const size = (o.size || '1600x960').split('x').map(Number);
	const given = o.project && {files: readProject(o.project), title: basename(resolve(o.project)), folder: true};
	const steps = JSON.parse(readFileSync(stepFile, 'utf8')), results = [];
	mkdirSync(out, {recursive: true});
	const {page, close} = await open(size, given, o.browser);
	try {
		rmSync(join(out, 'exports'), {recursive: true, force: true});
		mkdirSync(join(out, 'exports'));
		await page.send('Page.setDownloadBehavior', {behavior: 'allow', downloadPath: resolve(out, 'exports')});
		await page.send('Page.setInterceptFileChooserDialog', {enabled: true});
		await start(page, () => page.send('Page.navigate', {url: pathToFileURL(resolve(file)).href}));
		for (const step of steps) {
			if (step.only && step.only !== 'html') { results.push({step}); continue; }
			const result = {step}, before = page.problems.length, begin = Date.now();
			try {
				await page.run('__esql.quiet()');
				const value = await perform(page, step, dirname(resolve(stepFile)));
				if (value !== undefined) result.value = value;
				await settle(page, step.wait ?? 150, step.busy);
				result.ms = Date.now() - begin - (step.wait ?? 150);
				result.blocked = await page.run('__esql.blocked()');
				if (step.list) {
					result.controls = await page.run('__esql.list()');
					result.grids = await page.run('__esql.grids()');
					result.texts = await page.run('__esql.texts()');
				}
				if (step.shot) writeFileSync(join(out, step.shot + '.png'), Buffer.from((await page.send('Page.captureScreenshot', {format: 'png'})).data, 'base64'));
				result.message = await page.run('__esql.message()');
			} catch (error) { result.error = String(error.message || error).split('\n')[0]; }
			if (page.problems.length > before) result.exceptions = page.problems.slice(before);
			results.push(result);
		}
		for (let i = 0; i < 200 && page.downloads.size; i++) await pause(50); // The browser would drop an unfinished one.
		if (o.files) {
			rmSync(o.files, {recursive: true, force: true});
			for (const [p, text] of Object.entries(await page.run('esqlProject.disk() || esqlProject.files()'))) {
				mkdirSync(dirname(join(o.files, p)), {recursive: true});
				writeFileSync(join(o.files, p), text);
			}
		}
	} finally { await close(); }
	writeFileSync(join(out, 'result.json'), JSON.stringify(results, null, 1));
	const bad = results.filter(r => r.error || r.exceptions);
	for (const r of bad) console.log('PROBLEM', JSON.stringify(r.step), r.error || '', (r.exceptions || []).join('\n'));
	console.log(`${results.length} steps, ${results.filter(r => r.controls).length} inventories, ${bad.length} problems`);
	process.exitCode = bad.length ? 1 : 0;
}

main().catch(error => { console.error(error.message); process.exitCode = 2; });
