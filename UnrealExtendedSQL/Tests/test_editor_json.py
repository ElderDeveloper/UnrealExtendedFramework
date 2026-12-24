"""The JSON rules and the code colours of the HTML editor, in the real page. Tools/test_esql_json.py and the native test
Window.Json.Rules read the same table. Skipped without Node 22 or a browser."""
import json
from pathlib import Path
import shutil
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / "EditorParity"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Tools"))
sys.dont_write_bytecode = True

from esql_source import cell, read_tree  # noqa: E402
from esql_work import execute  # noqa: E402
from test_parity import Folder as _Folder, HERE, PLUGIN, SAMPLE, SKIP  # noqa: E402

TABLE = PLUGIN / "Tools/json_cases.json"
CHECK = r"""(cases=>{
 const wrong=[];let count=0;
 const said=work=>{try{return [work(),null]}catch(e){return [null,e.message]}};
 const check=(what,got,wanted)=>{count++;if(JSON.stringify(got)!==JSON.stringify(wanted))wrong.push([what,got,wanted])};
 const edit=({text,path,operation:o,member,raw})=>{
  const root=readJson(text),node=jFind(root,path);
  if(!node)throw Error('Missing JSON member');
  if(o==='replace'){readJson(raw);return jEdits.replace(root,node,raw)}
  if(o==='add'){if(!node.items)throw Error('Select an object or array');return jEdits.add(root,node,member,raw)}
  if(o==='rename'){if(node.key===undefined)throw Error('Only object keys can be renamed');return jEdits.rename(root,node,member)}
  if(o==='copy'||o==='remove')return jEdits[o](root,node,member);
  const other=node.index+(o==='up'?-1:1);
  if(node.key!==undefined||!node.parent.items[other])throw Error('Cannot move this array entry');
  return jEdits.move(root,o==='up'?node.parent.items[other]:node)
 };
 for(const c of cases.documents)check(c.text,said(()=>readJson(c.text+(c.repeat||'').repeat(c.times||0)+(c.end||'')))[1],c.error);
 for(const c of cases.edits)check(c,said(()=>{const text=edit(c);readJson(text);return text}),[c.result??null,c.error??null]);
 for(const c of cases.formats)check(c.text,[jFormat(readJson(c.text),true),jFormat(readJson(c.text),false)],[c.format,c.minify]);
 for(const c of cases.paths)check(c.text,jPath(c.path),c.text);
 for(const c of cases.quotes)check(c.quoted,[JSON.stringify(c.words),'"'+jVisible(c.words)+'"',jHidden.test(c.words),jHiddenInLine.test(c.words)],[c.quoted,c.visible,c.field,c.line]);
 for(const c of cases.inks)check(c.text,c.language==='sql'?inkSql(c.text):inkJson(c.text),c.runs);
 for(const c of cases.languages)check(c.text,languageOf(c.text),c.language);
 return {count,wrong}
})"""


@unittest.skipIf(SKIP, SKIP)
class Json(_Folder):
    def test_shared_table(self):
        table = TABLE.read_text(encoding="ascii")
        result = self.page([dict(eval=f"{CHECK}({table})")])[0]
        self.assertNotIn("error", result)
        self.assertEqual([], result["value"]["wrong"])
        self.assertEqual(sum(map(len, json.loads(table).values())), result["value"]["count"])

    def test_the_steps_publish_the_exact_text(self):
        """Every change of steps/json.json. The two values are written here as a person reads them in the steps."""
        done = self.page(HERE / "steps/json.json", "--project", SAMPLE, "--files", self.root / "files")
        self.assertEqual([], [step for step in done if "error" in step or "exceptions" in step])
        self.assertRegex(done[-1]["message"], r"^Published 2 files")
        source, work = self.root / "Expedition", self.root / "work"
        shutil.copytree(SAMPLE, source)
        call = lambda action, **request: execute(action, source, work, request)
        call("init")
        for table, key, column, text in (
                ("mission", "beacon", "objectives", r'[{"action":"activate","target":"the \"old\"\nbeacon","count":1.10,"tags":[true,"first"]}]'),
                ("pilot", "bo", "loadout", '{ "tools" : [ {"id":"deep\\tscanner", "level":2.50} ,{"level":1E1} ],\n\t"preferences":'
                                           '{"alerts":true, "10":-0, "9":"\\u00e9\\/ \u00e9 \U0001f680", "note":null} }')):
            call("row_apply", table=table, op="update", key=[cell(key)], values={column: cell(text)})
        call("sync", expected_revision=call("preview")["revision"])
        wanted, got = read_tree(source), read_tree(self.root / "files")
        self.assertEqual(wanted.keys(), got.keys())
        for path in wanted:
            self.assertEqual(wanted[path], got[path], path)

    def keys(self, *steps):
        """The text of the raw area after these steps."""
        done = self.page([dict(click="jsonField:objectives"), dict(click="jRaw"), *steps, dict(eval="$('jText').value")])
        self.assertEqual([], [step for step in done if "error" in step or "exceptions" in step])
        return done[-1]["value"]

    def test_keys_of_a_code_area(self):
        typed = [dict(type="{", into="#jText"), dict(key="Enter"), dict(eval="document.execCommand('insertText',false,'1')"), dict(key="Enter"),
                 dict(eval="document.execCommand('insertText',false,'2')")]
        self.assertEqual("{\n  1\n  2", self.keys(*typed))
        self.assertEqual("{\n  1\n  2  ", self.keys(*typed, dict(key="Tab")))
        both = [*typed, dict(eval="$('jText').select()"), dict(key="Tab")]
        self.assertEqual("  {\n    1\n    2", self.keys(*both))

    def test_long_values_have_few_lines_and_keep_their_text(self):
        """20,000 entries. Only the visible lines exist, and an edit changes its own bytes."""
        steps = [dict(eval="(async()=>{const s=capture(),l=rowsOf(s,'mission');l[0]={...l[0],objectives:'['+'{\"n\":1.50},'.repeat(20000)+'0]'};await applyEdit(s)})()"),
                 dict(click="jsonField:objectives"), dict(eval="document.querySelectorAll('.j-line').length"),
                 dict(eval="$('jTreeView').scrollTop=37*30000", wait=300), dict(eval="document.querySelector('.j-line .j-val').textContent"),
                 dict(eval="jsonDraft.lines.length"), dict(click="jDelete:30001"), dict(eval="[jsonDraft.text.length,jsonDraft.text.endsWith(',{\"n\":1.50},0]')]")]
        done = self.page(steps)
        self.assertEqual([], [step for step in done if "error" in step or "exceptions" in step])
        self.assertLess(done[2]["value"], 200)
        self.assertIn(done[4]["value"], ("1.50", "{ 1 }"))
        self.assertEqual(40002, done[5]["value"])
        self.assertTrue(done[7]["value"][1])
        self.assertLess(done[7]["value"][0], 2 + 11 * 20000 + 1)


del _Folder

if __name__ == "__main__":
    unittest.main()
