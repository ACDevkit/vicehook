# Surrender and arrest: script references and repeat-task guards

Written 2026-12-13 from the Florinida FR research library. **Offline observations only:**
Xbox Series build 1.0.2.1, executable timestamp `1794606036`, executable SHA-256
`e95020b2fa4a721db3df59fdecf75621730ac559d8835252f6c3b658d5a08993`.
No in-game test was run for this contribution, on any layer.

The scripts provide useful starting points for surrender, arrest and restraint mods:
they show where the game references the relevant natives and, in a few cases, how it
avoids submitting a task again. They do not establish a complete custody sequence or
a safe delay before applying cuffs.

## Direct native sites

[custody-call-sites.csv](custody-call-sites.csv) contains 132 direct native instruction
sites in 42 distinct programs from the 746-program snapshot (`script.rpf` and
`pack/story000/story000_script.rpf`). Counts are static instruction sites, not the
number of times the game executes a call. Unnamed programs retain their IDs.

| Native | Sites | Programs | Routines |
|---|---:|---:|---:|
| TASK_HANDS_UP | 31 | 23 | 28 |
| TASK_ARREST_PED | 26 | 10 | 19 |
| CUFF_PED | 11 | 7 | 11 |
| UNCUFF_PED | 21 | 10 | 19 |
| SET_ENABLE_HANDCUFFS | 23 | 4 | 21 |
| IS_PED_CUFFED | 20 | 6 | 15 |

The CSV's `program`, `routine`, `site`, `native_hash` and `handler_rva` are hexadecimal.
Routine and site values are script-code offsets in the saved SixNG listing; they are
not executable addresses. `handler_rva` is build-specific evidence, not an address to
hard-code into a plugin. `input_cells` and `result_cells` are decimal VM cell counts.
In particular, **four input cells for TASK_ARREST_PED do not mean four C++ arguments**:
the two entity values occupy two cells each in these listings. This is not a proposal
to change the SDK signatures.

## Start with criminalfail, but keep its actors separate

Program `ca6d261c` is identified as `criminalfail` by matching both its stored 32-bit
and 64-bit name identifiers.

| Routine | Native site | Observation |
|---|---|---|
| `20997` | `020d90` | TASK_HANDS_UP references subject `6007799c` and facing entity `c953349a`; the adjacent duration and penultimate values are both `-1`, with final value `0`. |
| `262c0` | `0266d0` | Another TASK_HANDS_UP site uses the player as the facing entity; the adjacent duration and penultimate values are both `-1`, with final value `1`. |
| `159f5` | `015ca5` | TASK_ARREST_PED references target `6e8bef03`. |

The subject at `20997` and the arrest target at `159f5` have different script entity
references. Their appearances in one program do not prove that the same actor raises
their hands and is then arrested. The meaning of the last TASK_HANDS_UP value also
needs a runtime check; these two sites do not isolate that value as the only difference.

For direct cuff and uncuff references, `coppatdown` (`354022b2`) is another useful
starting point: for example CUFF_PED at `00cac3` in routine `cab2`, and UNCUFF_PED at
`00cade` in routine `cacd`. They are separate routines, not evidence of playback order.

## Five checked branches skip a repeated request

[custody-status-guards.csv](custody-status-guards.csv) records five local branch
patterns around GET_SCRIPT_TASK_STATUS (handler RVA `44bf470`). The returned value
is tested for `0` or `1`; either value branches past the listed action site.
The selected task IDs are decimal: `97` (`0x61`) near TASK_HANDS_UP and `12` (`0x0c`)
near TASK_ARREST_PED.

| Program | Routine | Status check | Task ID | Skipped action site | Branch target |
|---|---|---|---:|---|---|
| `73251590` | `3dbd` | `0040c9` | 97 | `004100` | `004108` |
| `5a4d41dc` | `25cde` | `025f96` | 12 | `025fe9` | `025ff1` |
| `5a4d41dc` | `25cde` | `026600` | 12 | `026633` | `02663b` |
| `ca6d261c` | `20997` | `020d46` | 97 | `020d90` | `020f5c` |
| `cf622c02` | `1f8d7` | `01fa3f` | 97 | `01fa80` | `01fa88` |

For example, in `criminalfail` routine `20997`, check `020d46` queries task `97`.
The branch at `020d60` reaches `020f5c` when the returned status is `0` or `1`, bypassing
TASK_HANDS_UP at `020d90`. This establishes the local skip behavior. It does not name
every status value or prove that the actor has reached a visible hands-up pose.

Of the 19 routines containing a direct TASK_ARREST_PED site, 11 also contain a
GET_SCRIPT_TASK_STATUS site. None of those 19 routines directly calls CUFF_PED.
This is a routine-local observation: helpers, other scripts or engine tasks can still
apply cuffs. Co-occurrence of a status query alone does not prove that it guards arrest.

## Rechecking the evidence

The snapshot was indexed with [SixNG 0.38.1](https://github.com/holdmysocks/SixNG/tree/v0.38.1).
Use its `script-code --all` output for the same build and locate the CSV's program,
routine and site together. Each of the 132 native sites was checked against the saved
listing's handler RVA. For the five guards, inspect the task constant, status native,
zero/one tests and branch destination rather than relying on the nearest native name.
The reference CSVs contain metadata only; no executable script bodies or game assets
are included here.

Native names and hashes use the [ViceHook 0.3.2 native table](https://github.com/0x000NULL/vicehook/blob/v0.3.2/data/natives-1794606036.json),
derived from [ScriptHook VI NativeDB](https://github.com/modpapi/scripthook-vi), under
CC BY 4.0; see [ViceHook's attribution notice](../../NOTICE.md) and
[NativeDB licence](../../data/LICENSE-nativedb). The site and guard associations are
Florinida FR's offline research additions. The CSVs are selected, rearranged metadata
from that research, not an upstream NativeDB export.

Before turning these leads into a mod, check the actual actor roles, argument values,
task transitions and cuff state in game, and record the layer and build. In particular,
these observations provide no fixed arrest-to-cuff timeout, no proof that arrest sets
the cuff flag, and no confirmed paired animation or prisoner vehicle-entry sequence.
