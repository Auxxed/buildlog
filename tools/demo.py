#!/usr/bin/env python3
"""Make-believe repos for screenshots and for looking at the window offscreen.

    python3 -I tools/demo.py <folder>

Writes a few projects with commits spread over this week and the one before,
and some loose ends (changes, unpushed commits, a branch, a stash, a repo with
no remote), plus <folder>/.config/buildlog/config.json pointing at them. Run
the app with HOME=<folder> (paths then read ~/Work/...), or with
XDG_CONFIG_HOME=<folder>/.config where HOME is taken, as omarchy agent look app
--theme does. Nothing here is anyone's real work.
"""
import datetime as dt
import json
import os
import subprocess
import sys

NAME, EMAIL = "Demo", "demo@example.com"


def git(repo, *args, when=None):
    env = dict(os.environ, GIT_CONFIG_GLOBAL="/dev/null", GIT_CONFIG_NOSYSTEM="1",
               GIT_AUTHOR_NAME=NAME, GIT_AUTHOR_EMAIL=EMAIL,
               GIT_COMMITTER_NAME=NAME, GIT_COMMITTER_EMAIL=EMAIL)
    if when:
        env["GIT_AUTHOR_DATE"] = env["GIT_COMMITTER_DATE"] = when.strftime("%Y-%m-%d %H:%M:%S")
    subprocess.run(["git", "-C", repo, *args], env=env, check=True, capture_output=True)


def commit(repo, subject, when, lines=20, name="src/main.cpp"):
    path = os.path.join(repo, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    # Rewrite a quarter of what's there, so commits remove lines too.
    kept = open(path).read().splitlines(True) if os.path.exists(path) else []
    with open(path, "w") as f:
        f.write("".join(kept[len(kept) // 4:]) + "".join(f"// {subject} {i}\n" for i in range(lines)))
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", subject, when=when)


def project(root, folder, title, remote=True):
    repo = os.path.join(root, folder)
    os.makedirs(repo, exist_ok=True)
    git(repo, "init", "-q", "-b", "main")
    git(repo, "config", "user.name", NAME)
    git(repo, "config", "user.email", EMAIL)
    with open(os.path.join(repo, "README.md"), "w") as f:
        f.write(f"# {title}\n")
    if remote:
        bare = os.path.join(root, ".remotes", folder + ".git")
        os.makedirs(bare, exist_ok=True)
        git(bare, "init", "-q", "--bare")
        git(repo, "remote", "add", "origin", bare)
    return repo


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    base = os.path.abspath(sys.argv[1])
    root = os.path.join(base, "Work")
    if os.path.exists(root):
        sys.exit(f"{root} already exists")
    today = dt.date.today()
    monday = today - dt.timedelta(days=today.weekday())

    def at(week, day, hour, minute=0):
        when = dt.datetime.combine(monday + dt.timedelta(days=7 * week + day), dt.time(hour, minute))
        return min(when, dt.datetime.now() - dt.timedelta(minutes=5))

    plans = [
        ("tally", "Tally", True, [
            (-1, 0, 9, "Count from the keyboard", 120), (-1, 0, 11, "Undo and redo", 64),
            (-1, 1, 14, "Follow the Omarchy theme live", 210), (-1, 2, 10, "Danish and Arabic catalogs", 340),
            (-1, 3, 16, "Tests drive the real window", 180), (-1, 4, 12, "Release 1.0.0", 4),
            (0, 0, 10, "Reset with confirmation", 48), (0, 1, 15, "Counts survive a restart", 96),
        ]),
        ("lantern", "Lantern", True, [
            (-1, 1, 20, "Bar widget shows the room's light", 150), (-1, 2, 21, "Dim from the panel", 88),
            (-1, 5, 13, "Scenes for movie night (0.4.0)", 260), (0, 0, 19, "Fade instead of snapping", 40),
        ]),
        ("starfield", "Starfield Run", False, [
            (-1, 3, 22, "Ship drifts with momentum", 420), (-1, 4, 23, "Asteroids split in two", 310),
            (-1, 5, 1, "Shield pickup and a combo meter", 280), (-1, 6, 15, "Boss at wave ten", 520),
            (0, 1, 22, "Screen shake on hits", 60),
        ]),
        ("pomo", "Pomo", True, [
            (-1, 0, 8, "Work and break cycles", 140), (-1, 6, 10, "Daily tally", 70),
        ]),
        ("dotfiles", "Dotfiles", True, [
            (-1, 2, 18, "Hyprland keybinds for the new monitor", 24), (0, 0, 9, "Firefox profile tweaks", 12),
        ]),
    ]
    for folder, title, remote, commits in plans:
        repo = project(root, folder, title, remote)
        for i, (week, day, hour, subject, lines) in enumerate(commits):
            commit(repo, subject, at(week, day, hour, (i * 7) % 60), lines)
            if remote and week == -1:
                git(repo, "push", "-q", "origin", "main")
    # Loose ends: unpushed work, edits, a branch, a stash.
    tally = os.path.join(root, "tally")
    git(tally, "push", "-q", "origin", "main")
    commit(tally, "Count by tens with Shift", at(0, 2, 9), 30)
    with open(os.path.join(tally, "src/main.cpp"), "a") as f:
        f.write("// work in progress\n")
    with open(os.path.join(tally, "NOTES.md"), "w") as f:
        f.write("ideas\n")
    lantern = os.path.join(root, "lantern")
    git(lantern, "checkout", "-q", "-b", "sunrise-alarm")
    commit(lantern, "Sunrise alarm ramps up over 20 minutes", at(0, 1, 23), 90)
    git(lantern, "checkout", "-q", "main")
    pomo = os.path.join(root, "pomo")
    with open(os.path.join(pomo, "src/main.cpp"), "a") as f:
        f.write("// stashed idea\n")
    git(pomo, "stash", "-q")

    # The folder doubles as a home: with HOME set to it, paths read ~/Work/...
    config = os.path.join(base, ".config", "buildlog")
    os.makedirs(config, exist_ok=True)
    with open(os.path.join(config, "config.json"), "w") as f:
        json.dump({"roots": [root], "authors": [EMAIL]}, f, indent=2)
    print(f"HOME={base}  or  XDG_CONFIG_HOME={os.path.join(base, '.config')}")


if __name__ == "__main__":
    main()
