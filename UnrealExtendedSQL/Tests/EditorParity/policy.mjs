// Runs the page's replication rules on what the runtime answered: node policy.mjs <page.html> <cases.json>
// UnrealExtendedSQL.Window.Replication.PolicyCases writes and checks the cases.
import {readFileSync} from 'node:fs';

const [page, file] = process.argv.slice(2), text = readFileSync(page, 'utf8');
const from = text.indexOf('// ---- Replication rules ----'), to = text.indexOf('// ---- End of the replication rules ----');
if (from < 0 || to < from) throw Error('The page has no block of replication rules');
const {compileRules, projectRules, rowLine} = new Function(text.slice(from, to) + '\nreturn {compileRules, projectRules, rowLine}')();
const cases = JSON.parse(readFileSync(file, 'utf8')), wrong = [];
let refused = 0, rows = 0;
cases.forEach((c, index) => {
	const say = (what, runtime, html) => wrong.push(`case ${index}, ${what}\n  runtime ${JSON.stringify(runtime)}\n  html    ${JSON.stringify(html)}`);
	const tables = Object.fromEntries(c.tables.map(t => [t.name, t]));
	const info = t => tables[t] && {strict: true, columns: tables[t].columns, keys: tables[t].keys, lookups: new Set([tables[t].keys[0], ...tables[t].lookups]), types: Object.fromEntries(tables[t].columns.map((k, i) => [k, tables[t].types[i]]))};
	const {plan, issue} = compileRules(Object.fromEntries(c.policies.map((p, i) => [i, p])), info);
	const found = issue ? [issue.table, issue.field, issue.reason] : null;
	if (c.issue) refused++;
	if (JSON.stringify(found) !== JSON.stringify(c.issue || null)) return say('the rules', c.issue || 'compile', found || 'compile');
	if (issue) return;
	const sent = Object.fromEntries(plan.map(r => [r.table, r.sent.join()]));
	if (Object.keys({...sent, ...c.columns}).some(t => sent[t] !== c.columns[t])) return say('the columns of the guest', c.columns, sent);
	const cells = t => tables[t].rows.map(r => Object.fromEntries(tables[t].columns.map((k, i) => [k, {type: r[i][0], value: r[i][1]}])));
	for (const v of c.viewers) {
		const seen = projectRules(plan, cells, {player: v.player, groups: v.groups, owners: new Map(Object.entries(v.owners))});
		const names = [...new Set([...Object.keys(v.seen), ...Object.keys(seen)])];
		for (const t of names) {
			const html = (seen[t] || []).map(r => rowLine(plan.find(p => p.table === t).sent, r)), runtime = v.seen[t] || [];
			rows += runtime.length;
			if (JSON.stringify(html) !== JSON.stringify(runtime)) { const i = runtime.findIndex((x, n) => x !== html[n]); say(`${t} for "${v.player}", row ${i}`, runtime[i] ?? runtime.length, html[i] ?? html.length); }
		}
	}
});
for (const w of wrong.slice(0, 12)) console.log(w);
console.log(`${cases.length} cases, ${refused} refused, ${rows} rows, ${wrong.length} differences`);
process.exit(wrong.length ? 1 : 0);
