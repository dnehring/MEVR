// SPDX-License-Identifier: MIT
// GET /api/cleanup, run daily by Vercel Cron (vercel.json): deletes report zips older than 90 days and the rate counters older
// than 2 days, so the store never grows past about three months of reports (research/101). Vercel sends
// "Authorization: Bearer <CRON_SECRET>"; anyone else is refused.
import { del, list } from '@vercel/blob';
import { clean, expired } from '../lib/issue.js';

/** @param {Request} request */
export async function GET(request) {
    const secret = clean(process.env.CRON_SECRET);
    const sent = clean(request.headers.get('authorization') ?? '').replace(/^Bearer\s+﻿?/, '');
    if (!secret || sent !== secret) {
        return new Response('forbidden', { status: 403 });
    }
    const now = new Date();
    let deleted = 0;
    /** @type {string | undefined} */
    let cursor;
    do {
        /** @type {import('@vercel/blob').ListBlobResult} */
        const page = await list({ cursor, limit: 1000 });
        const old = page.blobs.filter((b) => expired(b.pathname, new Date(b.uploadedAt), now)).map((b) => b.url);
        if (old.length > 0) {
            await del(old);
            deleted += old.length;
        }
        cursor = page.hasMore ? page.cursor : undefined;
    } while (cursor);
    return Response.json({ ok: true, deleted });
}
