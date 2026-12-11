# Build Log

![Build Log showing a week of commits across five projects](docs/week.png)

What you built this week, and what's left hanging, across every git repo on the
machine. One window, two views:

- **Week**: commits, lines added and removed, projects and versions shipped,
  Monday to Sunday, with a bar for each day. Pick a project to see its commits;
  step back through earlier weeks.
- **Loose ends**: work that exists only in a folder on this machine. Changes
  not committed, commits not pushed, branches not merged into the current one,
  other worktrees with changes, stashes, and repos with no remote at all. The
  riskiest repo comes first.

![The loose ends of five projects](docs/loose-ends.png)

Build Log only reads. It never commits, pushes or changes a repo, and runs git
with `GIT_OPTIONAL_LOCKS=0`, so a scan never holds the index lock while you
work. Enter opens a terminal in the selected repo to deal with what it found.

## Keys

| Key | Does |
| --- | --- |
| `Tab`, `1`, `2` | Switch between the week and the loose ends |
| `↑` `↓`, `J` `K`, `Home` `End` | Pick a project |
| `←` `→` | Earlier or later week |
| `T` | Back to this week |
| `Enter`, `Space` | Open a terminal in the project |
| `O` | Open the project's web page (its `origin`) |
| `PgUp` `PgDn` | Scroll the details |
| `R`, `F5` | Read every repo again |
| `?` | Show or hide the shortcuts |
| `Q` | Quit |

The window reads the repos again when it comes back to the front, if the last
read is over a minute old.

## What it reads

- Git repos up to two folders deep under `~/Work`, `~/Code`, `~/Projects`,
  `~/src` and `~/.config/omarchy/plugins` (the ones that exist). Symlinked copies
  and worktrees of one repository count once.
- Your commits only. Without `authors` in the settings, "you" is every git
  identity set up on the machine: the global `user.name` and `user.email` and
  each repo's own. A plugin cloned from someone else has no identity of yours
  and isn't listed.
- Every branch, remote and tag; merges are skipped. Line counts leave out lock
  files, minified and vendored code, and SVGs.
- Versions from commit subjects (`... (1.6.0)`, `Release 0.9.0`, `v0.2 ...`) and
  version tags made that week.
- "Not pushed" means on no remote at all, so a commit pushed to any branch is
  safe. A branch is a loose end when the current branch doesn't have all of its
  commits.

## Settings

`~/.config/buildlog/config.json` is optional, and each key overrides the default:

```json
{
  "roots": ["~/Work", "~/.config/omarchy/plugins"],
  "authors": ["you@example.com"],
  "names": {"auxxed.lights": "Lights"},
  "skip": ["node_modules", "third_party", "vendor"],
  "ignore_lines": ["*.lock", "*.min.js"]
}
```

A project's name comes from `names`, then an Omarchy plugin's `manifest.json`,
then the README's first `# Heading`, then its folder.

## Command line

The same scan without a window, for scripts and agents:

```sh
buildlog week                    # this week, as text
buildlog week --weeks-ago 1 --json
buildlog loose                   # every loose end
buildlog loose --json
```

Exit status 0 when the scan worked, 1 on a usage error or when git is missing.

## Build

```sh
bin/build        # cmake into build/
bin/test         # builds, then runs the tests offscreen
cmake --install build --prefix ~/.local   # into the app launcher, for this user
```

C++17 and Qt 6 (base, declarative, Wayland, SVG). `python3 -I tools/demo.py <folder>`
makes a set of made-up repos to look at; the screenshots above come from it.
