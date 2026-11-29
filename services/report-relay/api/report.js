// SPDX-License-Identifier: MIT
// POST /api/report (research/101): a bug report from MEVR's in-game menu becomes a GitHub issue, and its zip goes to the
// private Blob store. multipart/form-data: report (the zip, application/zip, at most 4 MB) and the fields lib/issue.js
// checks (install, game, version, title, description, summary). Answers {ok, issue, url} or {ok: false, error}.
// Environment: GITHUB_APP_ID, GITHUB_APP_PRIVATE_KEY, GITHUB_REPO ("owner/name"), GITHUB_INSTALLATION_ID (optional: found from
// the repository),
// BLOB_READ_WRITE_TOKEN (set when the Blob store is connected), and optionally MAX_PER_INSTALL_PER_DAY (5) and
// MAX_PER_DAY (200).
import { list, put } from '@vercel/blob';
import { App } from 'octokit';
import { randomUUID } from 'node:crypto';
import { MAX_ZIP_BYTES, buildIssue, checkFields, clean, ratePrefix, zipPath } from '../lib/issue.js';

/** @param {number} status @param {Record<string, unknown>} body */
function answer(status, body) {
    return Response.json(body, { status, headers: { 'Cache-Control': 'no-store' } });
}

/** @param {string} prefix */
async function count(prefix) {
    let n = 0;
    /** @type {string | undefined} */
    let cursor;
    do {
        /** @type {import('@vercel/blob').ListBlobResult} */
        const page = await list({ prefix, cursor, limit: 1000 });
        n += page.blobs.length;
        cursor = page.hasMore ? page.cursor : undefined;
    } while (cursor);
    return n;
}

/** @param {Request} request */
export async function POST(request) {
    const env = process.env;
    const appId = clean(env.GITHUB_APP_ID);
    const privateKey = clean(env.GITHUB_APP_PRIVATE_KEY).replace(/\\n/g, '\n');
    const [owner, repo] = clean(env.GITHUB_REPO).split('/');
    if (!appId || !privateKey || !owner || !repo) {
        return answer(503, { ok: false, error: "the relay isn't set up (GITHUB_APP_ID, GITHUB_APP_PRIVATE_KEY, GITHUB_REPO)" });
    }
    const length = Number(request.headers.get('content-length') ?? '0');
    if (length > MAX_ZIP_BYTES + 64 * 1024) return answer(413, { ok: false, error: 'the report is over 4 MB' });

    let form;
    try {
        form = await request.formData();
    } catch {
        return answer(400, { ok: false, error: 'expected multipart/form-data' });
    }
    /** @type {Record<string, unknown>} */
    const values = {};
    for (const [k, v] of form.entries()) if (typeof v === 'string') values[k] = v;
    const checked = checkFields(values);
    if (!checked.ok) return answer(checked.status, { ok: false, error: checked.error });
    const fields = checked.fields;
    const zip = form.get('report');
    if (!(zip instanceof Blob) || zip.size === 0 || zip.size > MAX_ZIP_BYTES) {
        return answer(400, { ok: false, error: 'report: a zip of at most 4 MB' });
    }
    const head = new Uint8Array(await zip.slice(0, 4).arrayBuffer());
    if (head[0] !== 0x50 || head[1] !== 0x4b) return answer(400, { ok: false, error: 'report: not a zip' });

    const now = new Date();
    const perInstall = Number(env.MAX_PER_INSTALL_PER_DAY ?? '5');
    const perDay = Number(env.MAX_PER_DAY ?? '200');
    if ((await count(ratePrefix(now, fields.install))) >= perInstall) {
        return answer(429, { ok: false, error: `at most ${perInstall} reports a day from one install` });
    }
    if ((await count(`rate/${now.toISOString().slice(0, 10)}/`)) >= perDay) {
        return answer(429, { ok: false, error: 'the relay has taken its reports for today' });
    }

    const id = randomUUID();
    const stored = zipPath(now, id);
    // Plain bytes for both: the deployed Blob client refused the form's File and an empty marker ("body is required").
    const bytes = Buffer.from(await zip.arrayBuffer());
    await put(stored, bytes, { access: 'private', contentType: 'application/zip', addRandomSuffix: false });
    await put(ratePrefix(now, fields.install) + id, Buffer.from('1'), { access: 'private', contentType: 'text/plain', addRandomSuffix: false });

    const app = new App({ appId, privateKey });
    // GITHUB_INSTALLATION_ID if set, else the App's installation on the repository, asked with the App's own key.
    const installationId = Number(clean(env.GITHUB_INSTALLATION_ID) || '0') ||
        (await app.octokit.rest.apps.getRepoInstallation({ owner, repo })).data.id;
    const octokit = await app.getInstallationOctokit(installationId);
    const issue = buildIssue(fields, stored);
    const created = await octokit.rest.issues.create({ owner, repo, title: issue.title, body: issue.body, labels: issue.labels });
    return answer(201, { ok: true, issue: created.data.number, url: created.data.html_url });
}
