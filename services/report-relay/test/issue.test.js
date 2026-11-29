// SPDX-License-Identifier: MIT
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { buildIssue, checkFields, clean, expired, neutralize, ratePrefix, zipPath } from '../lib/issue.js';

test('clean drops a byte-order mark and the line ends', () => {
    assert.equal(clean('﻿5983103\r\n'), '5983103');
    assert.equal(clean(undefined), '');
    assert.equal(clean('﻿-----BEGIN RSA PRIVATE KEY-----\nx\n'), '-----BEGIN RSA PRIVATE KEY-----\nx');
});

const good = { install: 'abcDEF12-34', game: 'le1', version: '0.5.0 (commit 1a0622c)', title: 'Pistol clips the wall',
    description: 'I reloaded @someone\nand <b>it</b> went through ![x](http://e)', summary: 'MEVR: 0.5.0\nProblem: none' };

test('checkFields accepts a report and normalizes it', () => {
    const r = checkFields(good);
    assert.equal(r.ok, true);
    if (r.ok) assert.equal(r.fields.game, 'LE1');
});

test('checkFields refuses a bad install, game or a missing summary', () => {
    assert.equal(checkFields({ ...good, install: 'x' }).ok, false);
    assert.equal(checkFields({ ...good, install: '../../etc' }).ok, false);
    assert.equal(checkFields({ ...good, game: 'LE4' }).ok, false);
    assert.equal(checkFields({ ...good, summary: '' }).ok, false);
});

test('neutralize keeps mentions, HTML and images from acting', () => {
    const s = neutralize('@owner <script> ![i](u) ```');
    assert.ok(!s.includes('@o'));
    assert.ok(!s.includes('<'));
    assert.ok(!s.includes('!['));
    assert.ok(!s.includes('```'));
});

test('buildIssue quotes the words and labels it', () => {
    const r = checkFields(good);
    assert.ok(r.ok);
    if (!r.ok) return;
    const issue = buildIssue(r.fields, 'reports/2026-11/2026-11-29-id.zip');
    assert.equal(issue.title, '[Bug] Pistol clips the wall');
    assert.deepEqual(issue.labels, ['from-game', 'unverified', 'LE1']);
    assert.ok(issue.body.includes('> I reloaded @​someone'));
    assert.ok(issue.body.includes('reports/2026-11/2026-11-29-id.zip'));
    assert.ok(!issue.body.includes('<b>'));
});

test('keys and expiry', () => {
    const now = new Date('2026-11-29T12:00:00Z');
    assert.equal(zipPath(now, 'id'), 'reports/2026-11/2026-11-29-id.zip');
    assert.equal(ratePrefix(now, 'abc12345'), 'rate/2026-11-29/abc12345/');
    assert.equal(expired('reports/a.zip', new Date('2026-08-01T00:00:00Z'), now), true);
    assert.equal(expired('reports/a.zip', new Date('2026-11-01T00:00:00Z'), now), false);
    assert.equal(expired('rate/x', new Date('2026-11-26T00:00:00Z'), now), true);
    assert.equal(expired('other', new Date('2020-01-01T00:00:00Z'), now), false);
});
