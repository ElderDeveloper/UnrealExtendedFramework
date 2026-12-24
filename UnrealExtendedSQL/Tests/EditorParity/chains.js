// Random chains of edits in the page. After every step the kept databases, the views, the files, the undo steps and the saved
// draft have to be what a full compile of the same files gives. Run by test_parity.py:  await chains({kind, seed, steps})
window.chains = async function ({kind = 'plain', seed = 1, steps = 60, only}) {
	let state0 = seed * 2654435761 >>> 0;
	const random = () => { state0 = state0 + 0x6d2b79f5 | 0; let t = Math.imul(state0 ^ state0 >>> 15, 1 | state0); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
	const below = n => Math.floor(random() * n), one = list => list[below(list.length)], chance = p => random() < p;
	// A busy computer must not look like a wrong answer.
	const limited = ask;
	ask = (worker, message, seconds, more) => limited(worker, message, 300, more);
	const stable = v => JSON.stringify(v), oracle = startWorker(), faults = [], seen = {}, log = [];
	const count = name => { seen[name] = (seen[name] || 0) + 1; };

	// ---- A project with every form of table ----
	const files = {}, catalog = ['kind', 'item', 'slot', 'level', 'hand', 'flat', 'counter', 'odd'], world = ['player', 'bag', 'mood'];
	const local = t => p => catalog.includes(p) === catalog.includes(t);
	const text = (name, more = {}) => ({name, type: 'TEXT', ...more}), whole = (name, more = {}) => ({name, type: 'INTEGER', ...more});
	const managed = (table, columns, keys, references = [], checks) => { files[`schema/${table}.generated.sql`] = generatedSQL({table, columns, keys, references, ...(checks ? {checks} : {})}, local(table)); };
	const rows = (table, columns, list) => {
		const names = columns.split(' '), lit = v => v === null ? 'NULL' : typeof v === 'number' ? String(v) : v instanceof Array ? v[0] : textLiteral(v);
		files[(catalog.includes(table) ? 'rows/' : 'seeds/') + table + '.rows.sql'] = list.map(r => `INSERT INTO "${table}" (${names.map(n => `"${n}"`).join(',')}) VALUES (${r.map(lit).join(',')});\n`).join('');
	};
	const to = (column, table, key = 'id') => ({columns: [column], table, target: [key]});
	managed('kind', [text('id'), text('name', {not_null: true, unique: true})], ['id']);
	managed('item', [text('id'), text('kind', {not_null: true}), whole('cost', {not_null: true, default: {type: 'integer', value: '1'}, min: '0'}), {name: 'weight', type: 'REAL'},
		{name: 'tags', type: 'JSON', not_null: true}, {name: 'art', type: 'BLOB'}, text('parent'), text('rank', {choices: ['low', 'high', 'values']}), text('note'), text('code', {unique: true}), whole('big')], ['id'], [to('kind', 'kind'), to('parent', 'item')], ['"cost" < 900 OR "rank" = \'high\'']);
	managed('slot', [text('item'), whole('place', {not_null: true}), text('label', {indexed: true})], ['item', 'place'], [to('item', 'item')]);
	managed('level', [whole('id'), text('title', {unique: true}), text('item')], ['id'], [to('item', 'item')]);
	managed('player', [text('id'), text('kind'), whole('gold', {not_null: true})], ['id'], [to('kind', 'kind')]);
	managed('bag', [text('player'), whole('nr'), text('item'), whole('place')], ['player', 'nr'], [to('player', 'player'), {columns: ['item', 'place'], table: 'slot', target: ['item', 'place']}]);
	files['schema/hand.sql'] = 'CREATE TABLE hand (id TEXT NOT NULL PRIMARY KEY, kind TEXT REFERENCES kind(id) ON DELETE CASCADE, amount INTEGER, CHECK (amount <> 13));\nCREATE INDEX hand_kind ON hand(kind);\n';
	files['schema/flat.sql'] = 'CREATE TABLE flat (a TEXT NOT NULL, b INTEGER NOT NULL, c, PRIMARY KEY (a, b)) WITHOUT ROWID;\n';
	files['schema/counter.sql'] = 'CREATE TABLE counter (id INTEGER PRIMARY KEY AUTOINCREMENT, label TEXT);\n';
	files['schema/odd.sql'] = 'CREATE TABLE odd (id TEXT NOT NULL PRIMARY KEY, mark TEXT UNIQUE ON CONFLICT REPLACE);\n';
	files['schema/mood.sql'] = 'CREATE TABLE mood (id TEXT NOT NULL PRIMARY KEY, label TEXT);\n';
	files['seeds/world.sql'] = "INSERT INTO mood SELECT 'from ' || id, label FROM catalog.counter;\n";
	files['views/a_items.sql'] = 'CREATE VIEW a_items AS SELECT k.id, k.name, count(i.id) AS items, sum(i.cost) AS cost FROM kind k LEFT JOIN item i ON i.kind = k.id GROUP BY k.id;\n';
	files['views/b_order.sql'] = 'CREATE VIEW b_order AS SELECT id, note FROM item;\nCREATE VIEW b_first AS SELECT * FROM b_order LIMIT 5;\n';
	files['views/c_notes.sql'] = "CREATE VIEW c_notes AS SELECT id, json_extract(amount_text, '$.a') AS a FROM (SELECT id, CASE WHEN note LIKE '{%' THEN note ELSE '{}' END AS amount_text FROM item);\n";
	files['queries/items.sql'] = 'SELECT id, cost FROM item WHERE kind = :kind;\n';
	files['queries/items.contract.json'] = pretty({mode: 'read', columns: [{alias: 'id'}, {alias: 'cost'}]});
	if (kind === 'watched') {
		catalog.push('trail');
		files['schema/trail.sql'] = "CREATE TABLE trail (nr INTEGER, item TEXT);\nCREATE TRIGGER watch AFTER UPDATE ON flat BEGIN INSERT INTO trail(item) SELECT kind FROM item WHERE id IN (SELECT item FROM slot WHERE place = new.b); END;\n";
		files['scripts/levels.sql'] = 'UPDATE flat SET c = (SELECT count(*) FROM level) WHERE b = 1;\n';
	}
	if (kind === 'numbered') files['views/d_numbers.sql'] = 'CREATE VIEW d_numbers AS SELECT rowid AS nr, id FROM hand;\n';
	files['profile.json'] = pretty({format: 1, id: 'chains', databases: {catalog: {storage: 'image', tables: catalog}, world: {storage: 'memory', tables: world, attach: ['catalog']}}});
	const id = (letter, n) => letter + String(n).padStart(2, '0');
	rows('kind', 'id name', Array.from({length: 6}, (_, i) => [id('k', i), 'Kind ' + i]));
	rows('item', 'id kind cost weight tags art parent rank note code big', Array.from({length: 40}, (_, i) => [id('i', i), id('k', i % 5), i * 3, i % 3 ? [realText(i / 7)] : null, `{"n":${i}}`, i % 4 ? null : ["X'0" + i % 10 + "FF'"], i % 6 ? null : id('i', 1), one(['low', 'high', null]), i % 5 ? null : "It's -- a\nnote; " + i, i % 2 ? 'c' + i : null, i % 9 ? null : ['9007199254740993']]));
	rows('slot', 'item place label', Array.from({length: 30}, (_, i) => [id('i', Math.floor(i / 3)), i % 3 + 1, i % 2 ? 'left' : null]));
	rows('level', 'id title item', Array.from({length: 12}, (_, i) => [i * 5 + 1, i % 4 ? 'Level ' + i : null, id('i', i)]));
	rows('hand', 'id kind amount', Array.from({length: 15}, (_, i) => [id('h', i), i % 2 ? id('k', i % 5) : null, i * 2]));
	rows('flat', 'a b c', Array.from({length: 12}, (_, i) => [id('f', Math.floor(i / 2)), i % 2 + 1, i % 3 ? i : 'text']));
	rows('counter', 'id label', [[1, 'one'], [2, 'two'], [5, 'five']]);
	rows('odd', 'id mark', [['a', 'x'], ['b', 'y'], ['c', null]]);
	rows('player', 'id kind gold', Array.from({length: 8}, (_, i) => [id('p', i), i % 2 ? id('k', i % 5) : null, i * 10]));
	rows('bag', 'player nr item place', Array.from({length: 16}, (_, i) => [id('p', Math.floor(i / 2)), i % 2 + 1, i % 3 ? id('i', i % 10) : null, i % 3 ? i % 3 : null]));

	// ---- What a full compile says ----
	const compile = async texts => {
		try { return {views: (await ask(oracle, {mode: 'validate', seed: {project: seedOf(texts)}, params: {}}, 30)).views}; } catch (e) { return {error: e.message}; }
	};
	// Every row as SQLite stores it, in the order in which it lies there.
	const everything = () => 'SELECT ' + [...Object.keys(schema).map(t => [t, names(t)]), ...Object.entries(viewData).map(([v, d]) => [v, d.columns])]
		.map(([t, cs]) => `(SELECT json_group_array(json_array(${cs.map(c => `quote(${sqlName(c)})`)})) FROM ${sqlName(t)})`).join(', ');
	const stored = async seed => (await ask(oracle, {mode: 'query', seed, sql: everything(), params: {}}, 30)).out[0];
	const listed = (t, list) => new Map(list.map(r => [rowKey(t, r), r]));
	const slowChanges = () => tables.filter(t => keysFor(t).length).flatMap(t => {
		const before = listed(t, publishedRows(t)), now = listed(t, values(t));
		return [...new Set([...before.keys(), ...now.keys()])].filter(k => stable(before.get(k)) !== stable(now.get(k))).map(k => t + k + stable(before.get(k)) + stable(now.get(k)));
	}).sort();
	const fail = (what, more) => { faults.push({what, more, step: log.length, last: log.slice(-3)}); };
	const same = (what, a, b) => { const [x, y] = [stable(a) ?? '', stable(b) ?? '']; if (x !== y) { let i = 0; while (x[i] === y[i]) i++; fail(what, [x, y].map(v => v.slice(Math.max(0, i - 150), i + 250))); } };
	let past = [], future = [];
	const snapshot = () => compact(projectFiles()) + compact(renames());
	async function look(full) {
		const texts = projectFiles();
		const [moved, fresh] = [await stored({images: await copies()}), await stored({project: seedOf(texts)})];
		Object.keys(schema).concat(Object.keys(viewData)).forEach((t, i) => same('stored rows of ' + t, moved[i], fresh[i]));
		same('views', viewData, full.views);
		same('changes', changes().map(c => c.t + c.key + stable(c.before) + stable(c.after)).sort(), slowChanges());
		const again = await readProject(texts), sorted = list => list.map(stable).sort();
		for (const [t, info] of Object.entries(again.schema)) {
			same('editable ' + t, schema[t].readOnly, info.readOnly);
			same('shown rows of ' + t, sorted(values(t)), sorted(again.records[t]));
		}
	}

	// ---- Edits, right and wrong ----
	const long = 'line\n'.repeat(600), texts = ['a', "it's", 'x -- y', '1);\nINSERT', 'ünï 🚀', '', ' ', 'rowid', long, '{"a":1}', '{bad'];
	const someValue = (s, t, f) => {
		if (f.ref && chance(.8)) { const [p, k] = f.ref.split('.'); return s.records[p]?.length ? one(s.records[p])[k] : null; }
		if (chance(.12)) return null;
		if (f.type === 'ANY') return one([{type: 'text', value: one(texts)}, {type: 'integer', value: String(below(90))}, {type: 'real', value: '1.5'}, {type: 'blob', value: '0aff'}]);
		if (f.type === 'JSON') return one(['{}', '{"n":5}', '[1,2]', '"x"', 'not json']);
		if (f.type === 'REAL') return one([0, 1.5, 0.1, -2.25, 1e21, random()]);
		if (f.type === 'BLOB') return one(['', '00ff', 'abc']);
		if (f.type === 'INTEGER') return one([0, 1, 7, below(50), 13, 950, -1, '9223372036854775807', 1.5]);
		if (f.choices) return one([...f.choices, 'other']);
		return f.unique && chance(.4) ? one(s.records[t])?.[f.name] ?? null : one(texts) + (chance(.5) ? below(99) : '');
	};
	const newKey = (s, t, f, like) => f.ref ? someValue(s, t, f) : f.type === 'INTEGER' ? below(70) : (like?.[f.name] ?? id(t[0], below(50))) + one(['', 'a', 'm', String(below(9))]);
	const open = s => Object.keys(s.schema).filter(t => !s.schema[t].readOnly);
	const edits = {
		cell(s, t, list, at) { const f = one(s.schema[t].fields.filter(f => !f.pk)); if (f && list.length) list[at] = {...list[at], [f.name]: someValue(s, t, f)}; },
		key(s, t, list, at) {
			if (!list.length) return;
			const old = list[at], f = one(s.schema[t].fields.filter(f => f.pk)), next = newKey(s, t, f, old);
			list[at] = {...old, [f.name]: next};
			if (chance(.7)) for (const [c, info] of Object.entries(s.schema)) for (const g of info.fields) if (g.ref === t + '.' + f.name && !info.readOnly) {
				const users = rowsOf(s, c); users.forEach((r, i) => { if (r[g.name] === old[f.name]) users[i] = {...r, [g.name]: next}; });
			}
		},
		add(s, t, list, at, many = 1) {
			for (let i = 0; i < many; i++) {
				const row = {};
				for (const f of s.schema[t].fields) row[f.name] = f.pk ? newKey(s, t, f, list[at]) : list.length && !f.unique && chance(.8) ? one(list)[f.name] : someValue(s, t, f);
				if (many > 1 && list.some(r => rowKey(t, r, s.schema) === rowKey(t, row, s.schema))) continue;
				if (many > 1) for (const f of s.schema[t].fields) if (f.unique && !f.pk) row[f.name] = f.required ? 'many ' + random() : null;
				list.splice(chance(.5) ? at : list.length, 0, row);
			}
		},
		many(s, t, list, at) { this.add(s, t, list, at, 25); },
		remove(s, t, list, at) { list.splice(at, chance(.8) ? 1 : 4); },
		copy(s, t, list, at) { if (list.length) list[at] = {...list[at]}; },
		order(s, t, list) { list.reverse(); },
		// Two different faults that only SQLite sees. A compile names the one that it meets first.
		faults(s) {
			const items = s.schema.item?.fields.some(f => f.name === 'code') && rowsOf(s, 'item'); if (!items || items.length < 6) return;
			const [a, b, c] = [below(2), 2 + below(2), 4 + below(items.length - 4)];
			const wrong = [r => ({...r, code: items.find(x => x !== r && x.code)?.code ?? 'c1'}), r => ({...r, cost: 950, rank: 'low'})]; if (chance(.5)) wrong.reverse();
			items[a] = wrong[0](items[a]); items[chance(.5) ? b : c] = wrong[1](items[chance(.5) ? b : c]);
		},
		swap(s, t, list, at) { const f = s.schema[t].fields.find(f => f.unique && !f.pk), other = below(list.length); if (f && list.length > 1) [list[at], list[other]] = [{...list[at], [f.name]: list[other][f.name]}, {...list[other], [f.name]: list[at][f.name]}]; }
	};
	const often = ['cell', 'cell', 'cell', 'cell', 'key', 'key', 'add', 'add', 'remove', 'remove', 'many', 'swap', 'copy', 'order', 'faults'];
	const designs = {
		column(s, info, t) { const name = 'extra' + below(4); if (info.fields.some(f => f.name === name)) return false; const dft = one([null, '5']); info.fields.push(col(name, 'TEXT', {dft})); s.records[t] = s.records[t].map(r => ({...r, [name]: dft})); },
		rename(s, info, t) { const f = one(info.fields.filter(f => !f.pk && !f.ref && !['cost', 'rank', 'note'].includes(f.name))); if (!f) return false; const old = f.name, name = old.length > 20 ? 'short' : old + 'x'; f.name = name; s.records[t] = s.records[t].map(r => Object.fromEntries(Object.entries(r).map(([k, v]) => [k === old ? name : k, v]))); },
		drop(s, info, t) { const f = one(info.fields.filter(f => /^extra|^label|^art/.test(f.name))); if (!f) return false; info.fields = info.fields.filter(x => x !== f); s.records[t] = s.records[t].map(({[f.name]: _, ...r}) => r); },
		unique(s, info) { const f = one(info.fields.filter(f => !f.pk)); f.unique = !f.unique; },
		// Whole tables: another name, another database, a new one, one less.
		table(s, info, t) {
			const name = 'moved_' + t.replace(/^moved_/, '').slice(0, 20) + below(3); if (s.schema[name]) return false;
			for (const other of Object.values(s.schema)) { for (const f of other.fields) if (f.ref?.split('.')[0] === t) f.ref = name + '.' + f.ref.split('.')[1]; for (const l of other.links || []) if (l.table === t) l.table = name; }
			s.schema = Object.fromEntries(Object.entries(s.schema).map(([k, v]) => [k === t ? name : k, v])); s.records[name] = s.records[t]; delete s.records[t];
		},
		database(s, info) { info.catalog = !info.catalog; },
		create(s) { const name = 'fresh' + below(3); if (s.schema[name]) return false; s.schema[name] = {fields: [col('id', 'TEXT', {pk: true, pkOrd: 1, required: true}), col('kind', 'TEXT', {ref: 'kind.id'})], links: [], managed: true, catalog: chance(.5)}; s.records[name] = [{id: 'one', kind: null}, {id: 'two', kind: records.kind?.[0]?.id ?? null}]; },
		gone(s, info, t) { delete s.schema[t]; delete s.records[t]; },
		index(s, info) { const f = one(info.fields.filter(f => !f.pk)); f.indexed = !f.indexed; }
	};
	const queries = ['SELECT id, cost FROM item WHERE kind = :kind ORDER BY cost;\n', 'SELECT id, cost FROM items;\n', 'SELECT id AS other FROM item;\n', 'SELECT id, cost FROM item WHERE kind = :kind;\n', 'SELECT id, cost FROM b_order;\n'];
	const views = ['CREATE VIEW a_items AS SELECT id, name FROM kind;\n', 'CREATE VIEW a_items AS SELECT id, nothing FROM kind;\n', files['views/a_items.sql'], 'CREATE VIEW a_items AS SELECT i.id, k.name FROM item i JOIN kind k ON k.id = i.kind;\n'];

	// Rows that a trigger, a script or a conflict clause turns into others were not what the edit asked for.
	async function stays(s) {
		const {records: held} = await readProject(projectFiles(s)), sorted = list => (list || []).map(stable).sort();
		for (const t of Object.keys(held)) if (!s.schema[t].readOnly && !s.schema[t].fixed && stable(sorted(held[t])) !== stable(sorted(s.records[t]))) throw Error(t + ' would not keep these rows. A trigger, a script or an ON CONFLICT clause changes them.');
	}
	async function propose(what, s) {
		// The full answer first: every rule on every row, then a compile of all files.
		let wanted;
		const unchanged = !fileChanges(projectFiles(), projectFiles(s)).length;
		try { checkState(s, true); wanted = unchanged ? {views: viewData} : await compile(projectFiles(s)); if (!unchanged && !wanted.error) await stays(s); } catch (e) { wanted = {error: e.message}; }
		const before = snapshot(), steps = historyBack.length;
		let error;
		try { await applyEdit(s, () => {}); } catch (e) { error = e.message; }
		log.push([what, error || (unchanged ? 'same' : 'ok')]); count(what); count(error ? 'refused' : unchanged ? 'unchanged' : 'accepted');
		same('answer', error, wanted.error);
		if (error || unchanged) { same('a refused edit changes nothing', snapshot(), before); same('no undo step', historyBack.length, steps); }
		else { past.push(before); if (past.length > 80) past.shift(); future = []; }
		await look(error ? {views: viewData} : wanted);
	}
	async function reopen() {
		await saving;
		const before = [snapshot(), changeCount(), stable(viewData)];
		await openSaved('chains'); await saving;
		same('the draft after a reload', [snapshot(), changeCount(), stable(viewData)], before);
		past = []; future = []; log.push(['reopen']); count('reopen');
		await look(await compile(projectFiles()));
	}
	await storage.remove('chains');
	await openProject(files, {key: 'chains', title: 'Chains'});
	await look(await compile(files));
	for (let i = 0; i < steps && faults.length < 5; i++) {
		const kind = only ? one(only) : one(['row', 'row', 'row', 'row', 'row', 'row', 'row', 'row', 'undo', 'undo', 'redo', 'design', 'query', 'view', 'reopen', 'publish', 'ask']);
		if (kind === 'row') {
			const s = capture(), what = [];
			for (let n = chance(.75) ? 1 : 1 + below(3); n--;) { const t = one([...open(s), ...['item', 'item', 'slot', 'kind'].filter(t => open(s).includes(t))]), list = rowsOf(s, t), name = one(often); edits[name](s, t, list, below(Math.max(1, list.length))); what.push(name + ' ' + t); }
			await propose(what.length > 1 ? 'several' : what[0], s);
		} else if (kind === 'design') {
			const s = capture(), t = one(Object.keys(s.schema).filter(t => s.schema[t].managed)), name = one(Object.keys(designs));
			if (designs[name](s, s.schema[t], t) !== false) await propose('design ' + name, s);
		} else if (kind === 'query' || kind === 'view') {
			const s = capture(); s.texts[kind === 'query' ? 'queries/items.sql' : 'views/a_items.sql'] = one(kind === 'query' ? queries : views); await propose(kind, s);
		} else if (kind === 'undo' || kind === 'redo') {
			const [from, back] = kind === 'undo' ? [past, future] : [future, past];
			if (!from.length) continue;
			const now = snapshot(); moveHistory(kind === 'redo'); same(kind, snapshot(), from.pop()); back.push(now); log.push([kind]); count(kind);
			await look(await compile(projectFiles()));
		} else if (kind === 'reopen') await reopen();
		else if (kind === 'publish') { if (!fileChanges(project.files, projectFiles()).length) continue; publishDialog(); await publish(); past = []; future = []; log.push(['publish']); count('publish'); await look(await compile(projectFiles())); }
		else {
			for (const sql of ['SELECT * FROM item', 'SELECT rowid, id FROM hand', 'SELECT id FROM level', 'SELECT * FROM b_first'].filter(sql => { const from = sql.split('FROM ')[1]; return schema[from] || viewData[from]; })) {
				const [a, b] = [await runDB('query', sql), await runDB('query', sql, {}, {project: seedOf(projectFiles())})];
				same(sql, a.out, b.out);
			}
			count('ask');
		}
	}
	oracle.terminate(); await saving;
	return {kind, seed, seen, compiles: {...compiles}, faults};
};
