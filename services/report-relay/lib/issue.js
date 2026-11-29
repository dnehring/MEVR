// SPDX-License-Identifier: MIT
// The relay's pure parts (research/101): what a report may hold, the issue it becomes, the keys it is stored and counted
// under. No I/O here, so test/issue.test.js runs them with plain `node --test`.

/** Reports larger than this are refused (Vercel's request body limit is about 4.5 MB: the game keeps under it). */
export const MAX_ZIP_BYTES = 4 * 1024 * 1024;
export const MAX_TITLE = 120;
export const MAX_TEXT = 20000;
/** How long a report's zip is kept (the daily cleanup deletes older ones). */
export const KEEP_DAYS = 90;

/**
 * @typedef {{ title: string, description: string, summary: string, game: string, version: string, install: string }} Fields
 * @typedef {{ ok: true, fields: Fields } | { ok: false, status: number, error: string }} Checked
 */

/**
 * An environment variable as set: without a byte-order mark or the line ends around it. Windows PowerShell's pipe into
 * `vercel env add` put a BOM in front of each value (2026-11-29: the App's JWT failed on "Invalid character").
 * @param {string | undefined} v
 */
export function clean(v) {
    return (v ?? '').replace(/^﻿+/, '').replace(/^\s+|\s+$/g, '');
}

/** @param {unknown} v @param {number} max */
function text(v, max) {
    return typeof v === 'string' ? v.replace(/\r\n?/g, '\n').slice(0, max).trim() : '';
}

/**
 * Checks a report's form fields (the zip itself is checked by the caller).
 * @param {Record<string, unknown>} form
 * @returns {Checked}
 */
export function checkFields(form) {
    const install = text(form.install, 64);
    if (!/^[A-Za-z0-9_-]{8,64}$/.test(install)) {
        return { ok: false, status: 400, error: 'install: 8 to 64 letters, digits, - or _' };
    }
    const game = text(form.game, 8).toUpperCase();
    if (!['LE1', 'LE2', 'LE3'].includes(game)) {
        return { ok: false, status: 400, error: 'game: LE1, LE2 or LE3' };
    }
    const fields = {
        title: text(form.title, MAX_TITLE),
        description: text(form.description, MAX_TEXT),
        summary: text(form.summary, MAX_TEXT),
        game,
        version: text(form.version, 80),
        install,
    };
    if (!fields.summary) {
        return { ok: false, status: 400, error: 'summary: required' };
    }
    return { ok: true, fields };
}

/**
 * Text from an anonymous player, made harmless in an issue: no mentions (they notify people), no HTML, no images or links
 * that load from elsewhere, no closing of the block it sits in.
 * @param {string} s
 */
export function neutralize(s) {
    return s
        .replace(/@/g, '@​')
        .replace(/</g, '&lt;')
        .replace(/>/g, '&gt;')
        .replace(/!\[/g, '!​[')
        .replace(/```/g, '`​``');
}

const GAME_NAMES = { LE1: 'Mass Effect 1', LE2: 'Mass Effect 2', LE3: 'Mass Effect 3' };

/**
 * The issue a report becomes.
 * @param {Fields} f
 * @param {string} stored  the zip's pathname in the private store
 * @returns {{ title: string, body: string, labels: string[] }}
 */
export function buildIssue(f, stored) {
    const name = GAME_NAMES[/** @type {'LE1'|'LE2'|'LE3'} */ (f.game)];
    const title = '[Bug] ' + neutralize(f.title || f.description.split('\n')[0] || 'Report from the game').slice(0, MAX_TITLE);
    const said = f.description
        ? f.description.split('\n').map((line) => '> ' + neutralize(line)).join('\n')
        : '_The player didn\'t describe it._';
    const body = [
        `Filed from the game's menu (${name}, MEVR ${neutralize(f.version) || 'unknown'}). Not yet checked by a person.`,
        '',
        '### What the player said happened',
        '',
        said,
        '',
        '### Summary',
        '',
        '```text',
        neutralize(f.summary),
        '```',
        '',
        `The report zip (logs, settings, snapshot, the recent movements) is kept privately for ${KEEP_DAYS} days as \`${stored}\`.`,
        `Install \`${f.install}\`.`,
    ].join('\n');
    return { title, body, labels: ['from-game', 'unverified', f.game] };
}

/** @param {Date} now */
export function dayStamp(now) {
    return now.toISOString().slice(0, 10);
}

/** The private store's pathname for a report's zip. @param {Date} now @param {string} id */
export function zipPath(now, id) {
    return `reports/${now.toISOString().slice(0, 7)}/${dayStamp(now)}-${id}.zip`;
}

/** The counter markers: one one-byte blob per report, per install and per day. @param {Date} now @param {string} install */
export function ratePrefix(now, install) {
    return `rate/${dayStamp(now)}/${install}/`;
}

/**
 * Whether a stored pathname is past its keeping (reports: KEEP_DAYS; counters: 2 days).
 * @param {string} pathname @param {Date} uploadedAt @param {Date} now
 */
export function expired(pathname, uploadedAt, now) {
    const days = (now.getTime() - uploadedAt.getTime()) / 86400000;
    if (pathname.startsWith('rate/')) return days > 2;
    if (pathname.startsWith('reports/')) return days > KEEP_DAYS;
    return false;
}
