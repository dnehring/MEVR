# SPDX-License-Identifier: MIT
# The lines' pace for the sequels' scene runners (research/114 section 9, 2026-12-03: the audits were too slow): a line that has
# played -LineSeconds is skipped (`mevr convo exit skip`, the game's own skip), and the scene ends once its conversation is over,
# instead of every line playing its length and every scene its whole -Seconds. Dot-source after tools\steer-common.ps1 (it uses
# Steer-Ask and Steer-Note):
#
#   . tools\le2-halcyon-run\line-pace.ps1
#   Pace-Init -LineSeconds 5 [-Moment]    at the scene's start (0: no skip, no early end: every line its length)
#   Pace-Poll [-Cards <text>]             each poll (about a second): 'ended', 'skipped', 'wheel', 'line' or ''
#
# The rules: a new line is seen when `mevr thespian cards`' "the current line's recording has X s left" jumps up; nothing is skipped
# in a scene's first 8 s (its opening and walk-in play whole), with the wheel up (the runner's pick answers it), or with a second or
# less left; the scene has ended after 4 polls of "no conversation" once a conversation was seen (a moment, -Moment, has none: it
# never ends early). An entry whose finding needs its lines played out sets its own `lineSeconds` 0.
$script:PaceState = $null

function Pace-Init([double]$LineSeconds, [switch]$Moment) {
    $now = Get-Date
    $script:PaceState = @{ line = $LineSeconds; began = $now; lineFrom = $now; left = -1.0; none = 0; seen = $false; skips = 0;
        moment = [bool]$Moment }
    if ($LineSeconds -gt 0) { Steer-Note ("pace: each line moves on after {0} s" -f $LineSeconds) }
}

function Pace-Poll([string]$Cards = $null) {
    $p = $script:PaceState
    if ($null -eq $p -or $p.line -le 0) { return '' }
    if ($null -eq $Cards) { $Cards = (Steer-Ask 'mevr thespian cards').Trim() }
    $now = Get-Date
    if ($Cards -match 'thespian: no conversation') {
        $p.none++
        if ($p.seen -and -not $p.moment -and $p.none -ge 4) {
            Steer-Note ("pace: the conversation is over ({0} line(s) skipped)" -f $p.skips)
            return 'ended'
        }
        return ''
    }
    if ($Cards -notmatch '^thespian: wheel') { return '' }   # (an answer that isn't the cards: a console hiccup)
    $p.none = 0
    $p.seen = $true
    if ($Cards -match 'thespian: wheel up') {
        $p.lineFrom = $now
        $p.left = -1.0
        return 'wheel'
    }
    if ($Cards -notmatch "recording has (-?[0-9.]+) s left") { return 'line' }
    $left = [double]$Matches[1]
    if ($left -gt $p.left + 0.5) { $p.lineFrom = $now }   # its time left jumped up: a new line began
    $p.left = $left
    if ($left -gt 1.0 -and ($now - $p.lineFrom).TotalSeconds -ge $p.line -and ($now - $p.began).TotalSeconds -ge 8) {
        $said = (Steer-Ask 'mevr convo exit skip').Trim()
        $p.skips++
        $p.lineFrom = $now
        $p.left = -1.0
        Steer-Note ("pace: a line skipped after {0} s ({1} s of it left): {2}" -f $p.line, $left, $said)
        return 'skipped'
    }
    return 'line'
}
