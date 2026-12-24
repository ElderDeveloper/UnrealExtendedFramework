// Copyright Moon Punch Games. All Rights Reserved.
// Run in a clean, offline browser context. Compare only the editor's client area.
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {pathToFileURL} = require('node:url');
const {createHash} = require('node:crypto');

const screens = 'rig bank parts graph rules layers mask time ik scene net physics face cloth profile crowd replay render valid settings'.split(' ');
const file = (dir, id) => path.join(dir, id + '.png');
const sha256 = bytes => createHash('sha256').update(bytes).digest('hex');
const writeReport = (dir, filename, info) => fs.writeFileSync(path.join(dir, filename), JSON.stringify(info, null, 2) + '\n');

// Each screen starts from the same browser draft and preview time.
// Scrolling to zero first avoids different rail positions on shorter displays.
async function selectScreen(id) {
    document.activeElement.blur();
    document.getElementById('nav').scrollTop = 0;
    document.querySelector('#nav [data-act="go:' + id + '"]').click();
    playing = false;
    t = 640;
    document.getElementById('toast').hidden = true;
    render(true);
    await document.fonts.ready;
    await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const title = document.querySelector('#nav button.active');
    // Record CSS boundaries once the actual page is laid out. Specific regions
    // below take precedence over the work area when allocating pixels.
    const bounds = {};
    for (const [name, selector] of Object.entries({
        Workspace:'#work', Navigation:'#nav', Details:'#ins', Header:'#head',
        Toolbar:'#bar', Footer:'#foot', Timeline:'#work .timeline', Viewport:'#actor'
    })) {
        const element = document.querySelector(selector);
        if (!element) continue;
        const box = element.getBoundingClientRect();
        if (box.width && box.height) bounds[name] = [box.left,box.top,box.right,box.bottom].map(Math.round);
    }
    return {
        bounds,
        selected: title.dataset.act, title: title.title, controls: document.querySelectorAll('#work [data-act], #work [data-k], #ins [data-act], #ins [data-k]').length,
        work: document.getElementById('work').innerText.trim().length, details: document.getElementById('ins').innerText.trim().length,
        viewport: [innerWidth, innerHeight, devicePixelRatio]
    };
}

// Only the temporary profile receives edits. Exercise visible DOM controls.
async function exercise(page) {
    const click = action => page.locator('[data-act="' + action + '"]').first().click();
    const navigate = id => page.locator('#nav [data-act="go:' + id + '"]').click();
    const active = () => page.locator('#nav button.active').getAttribute('data-act');
    const count = () => page.locator('#board [data-node]').count();
    await page.keyboard.press('Control+k');
    await page.fill('#search', 'State graph');
    await page.press('#search', 'Enter');
    assert.equal(await active(), 'go:graph', 'screen finder');
    const before = await count();
    assert.ok(before > 1);
    await click('addState');
    assert.equal(await count(), before + 1);
    const name = page.locator('#ins [data-k$=".name"]').first();
    await name.fill('Parity run');
    await click('compile');
    assert.equal(await name.inputValue(), 'Parity run', 'committed field');
    await click('undo');
    assert.notEqual(await name.inputValue(), 'Parity run');
    await click('redo');
    assert.equal(await name.inputValue(), 'Parity run');
    await click('diff');
    assert.match(await page.innerText('#modal'), /Parity run/);
    await page.keyboard.press('Escape');
    await click('save');
    // Wait for navigator.locks and the host's asynchronous save acknowledgement before reloading.
    await page.waitForFunction(() => !dirty() && (typeof pendingWrites === 'undefined' || !pendingWrites));
    await page.reload();
    assert.equal(await count(), before + 1, 'saved graph after reload');

    await navigate('rules');
    await click('cueRule');
    assert.equal(await active(), 'go:time');
    await page.fill('#now', '320');
    await page.press('#now', 'Tab');
    assert.equal(await page.innerText('#timeRead'), '320 ms');
    await click('next');
    assert.ok(parseInt(await page.innerText('#timeRead')) > 320);
    await click('play');
    await page.waitForFunction(() => parseInt(document.getElementById('timeRead').textContent) > 370);
    await click('play');
    await click('capture');
    assert.equal(await active(), 'go:replay');
    await page.selectOption('#ins [data-k="forceFault"]', {label:'Joint drift'});
    assert.match(await page.innerText('#work'), /2\.80/);

    await navigate('rig');
    await page.check('#ins [data-k="missing"]');
    await click('compile');
    assert.equal(await active(), 'go:valid');
    assert.match(await page.innerText('#work'), /RB\.007/);
    await page.locator('#ins [data-act^="diag:"]').first().click();
    assert.equal(await active(), 'go:rig');
    await page.uncheck('#ins [data-k="missing"]');
    await click('compile');
    assert.equal(await active(), 'go:rig');
    await navigate('cloth');
    const pin = page.locator('[data-act="pinToggle:0"]');
    const previous = await pin.getAttribute('aria-pressed');
    await pin.click();
    assert.notEqual(await pin.getAttribute('aria-pressed'), previous);
    await click('undo');
    assert.equal(await pin.getAttribute('aria-pressed'), previous);
}

async function capture(html, output, width = '1440', height = '900') {
    const {chromium} = require('playwright');
    const viewport = {width:Number(width), height:Number(height)};
    const browser = await chromium.launch({channel:process.env.CHROME_CHANNEL || 'chrome', headless:true, chromiumSandbox:true});
    try {
        fs.mkdirSync(output, {recursive:true});
        const page = await browser.newPage({viewport, deviceScaleFactor:1, offline:true});
        page.setDefaultTimeout(5000);
        const errors = [];
        page.on('pageerror', e => errors.push(e.stack || e.message));
        await page.goto(pathToFileURL(html).href);
        const report = {
            browser:browser.version(), viewport, htmlSha256:sha256(fs.readFileSync(html)),
            screens:{}, controls:'pending'
        };
        const ids = await page.locator('#nav button').evaluateAll(buttons => buttons.map(b => b.dataset.act.substring(3)));
        assert.deepEqual(ids, screens, 'navigation order and coverage');
        for (const id of screens) {
            const info = await page.evaluate(selectScreen, id);
            assert.equal(info.selected, 'go:' + id);
            assert.ok(info.title && info.work && info.details && info.controls, 'empty screen ' + id);
            assert.deepEqual(info.viewport, [viewport.width, viewport.height, 1]);
            assert.deepEqual(errors, [], id);
            const bytes = await page.screenshot({path:file(output,id), type:'png'});
            report.screens[id] = {...info, pngSha256:sha256(bytes)};
        }
        writeReport(output, 'Capture.json', report);
        console.log('Captured ' + screens.length + ' screens in ' + path.resolve(output));
        await exercise(page);
        assert.deepEqual(errors, []);
        report.controls = 'passed';
        writeReport(output, 'Capture.json', report);
        console.log('Passed search, graph, edit, compile, undo, redo, diff, save/reload, cue, scrub, playback, capture, replay fault, validation, repair and cloth pin checks.');
    } finally {
        await browser.close();
    }
}

// Assign every pixel exactly once, including dividers and uncovered edges.
// Capture manifests from before panel measurements still give full-frame totals.
function partition(width, height, bounds = {}) {
    const owner = new Uint8Array(width * height);
    const labels = ['Dividers', ...Object.keys(bounds)];
    const rows = labels.map(name => ({name, pixels:0, changed:0, above8:0, error:0}));
    for (const [name, [x0,y0,x1,y1]] of Object.entries(bounds)) {
        const index = labels.indexOf(name);
        for (let y = Math.max(0,y0); y < Math.min(height,y1); ++y) {
            const l = Math.max(0,x0), r = Math.min(width,x1);
            if (l < r) owner.fill(index,y * width + l,y * width + r);
        }
    }
    if (labels.length === 1) rows[0].name = 'Frame';
    return {owner, rows};
}

function compare(reference, actual, output) {
    const {PNG} = require('pngjs');
    const report = JSON.parse(fs.readFileSync(path.join(reference, 'Capture.json'), 'utf8'));
    assert.notEqual(fs.realpathSync(reference), fs.realpathSync(actual), 'choose a separate editor capture directory');
    fs.mkdirSync(output, {recursive:true});
    assert.ok(![fs.realpathSync(reference), fs.realpathSync(actual)].includes(fs.realpathSync(output)), 'choose a separate report directory');
    const geometry = {};
    const sidecars = screens.filter(id => fs.existsSync(path.join(actual, id + '.bounds.json')));
    // Older capture sets predate geometry measurements. Never silently
    // mix measured and unmeasured frames in the same run.
    assert.ok(!sidecars.length || sidecars.length === screens.length, 'incomplete Slate geometry capture');
    if (sidecars.length) {
        for (const id of screens) {
            const native = JSON.parse(fs.readFileSync(path.join(actual, id + '.bounds.json'), 'utf8'));
            const html = report.screens[id].bounds;
            const mismatches = [];
            for (const name of new Set([...Object.keys(html), ...Object.keys(native)])) {
                const a = html[name], b = native[name];
                if (!a || !b || a.length !== 4 || b.length !== 4 || !a.every((v,i) => v === b[i]))
                    mismatches.push({name, html:a, slate:b});
            }
            geometry[id] = {native, expected:Object.keys(html).length, mismatches};
        }
    }
    const results = {}, panels = {};
    for (const id of screens) {
        const refBytes = fs.readFileSync(file(reference, id));
        assert.equal(sha256(refBytes), report.screens[id].pngSha256, 'stale reference ' + id);
        const ref = PNG.sync.read(refBytes);
        const image = PNG.sync.read(fs.readFileSync(file(actual, id)));
        const {width, height} = ref;
        assert.deepEqual([image.width,image.height], [width,height], 'size mismatch for ' + id);
        const delta = new PNG({width,height});
        const {owner,rows} = partition(width, height, report.screens[id].bounds);
        let changed = 0, above8 = 0, sum = 0, max = 0;
        // UE may store non-display alpha. Compare every displayed RGB channel, without masks.
        for (let i = 0; i < ref.data.length; i += 4) {
            const panel = rows[owner[i / 4]];
            panel.pixels++;
            let peak = 0;
            for (let c = 0; c < 3; c++) {
                const d = Math.abs(ref.data[i + c] - image.data[i + c]);
                peak = Math.max(peak, d);
                sum += d;
                panel.error += d;
                delta.data[i + c] = Math.min(255, d * 4);
            }
            delta.data[i + 3] = 255;
            if (peak) { changed++; panel.changed++; }
            if (peak > 8) { above8++; panel.above8++; }
            max = Math.max(max, peak);
        }
        const pixels = width * height;
        for (const [key, total] of Object.entries({pixels, changed, above8, error:sum})) {
            assert.equal(rows.reduce((n, row) => n + row[key], 0), total, id + ' panel ' + key);
        }
        panels[id] = rows.filter(r => r.pixels).map(({error,...r}) => ({
            ...r, exactPercent:100 * (r.pixels - r.changed) / r.pixels,
            meanAbsoluteError:error / (3 * r.pixels)
        })).sort((a,b) => b.changed - a.changed);
        results[id] = {
            changed, above8, exactPercent:100 * (pixels - changed) / pixels,
            meanAbsoluteError:sum / (pixels * 3), maxChannelError:max
        };
        fs.writeFileSync(file(output, id + '.diff'), PNG.sync.write(delta));
    }
    console.table(results);
    const identical = screens.every(id => !results[id].changed);
    writeReport(output, 'Comparison.json', {viewport:report.viewport, referenceHash:report.htmlSha256, identical, screens:results, panels, geometry});
    const drift = Object.entries(geometry).filter(([,v]) => v.mismatches.length);
    if (sidecars.length) console.log('All measured panel edges matched on ' + (screens.length - drift.length) + ' of ' + screens.length + ' screens.');
    if (!identical || drift.length) process.exitCode = 1;
}

async function main([mode, ...args]) {
    if (mode === 'capture' && (args.length === 2 || args.length === 4)) return capture(...args);
    if (mode === 'compare' && args.length === 3) return compare(...args);
    throw new Error('Usage: node StudioParity.cjs capture <html> <reference> [width height] | compare <reference> <editor> <report>');
}

main(process.argv.slice(2)).catch(error => {console.error(error); process.exitCode = 2;});
