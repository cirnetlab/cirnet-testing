"""Exercise the privileged workflow body offline using synthetic GitHub responses."""
import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import textwrap
from unittest.mock import patch

workflow = Path(__file__).resolve().parents[2] / ".github/workflows/retry-macos.yml"
body = compile(textwrap.dedent(workflow.read_text().split("run: |\n")[1]), str(workflow), "exec")
failure = {"annotation_level": "failure", "message": "The job was not acquired by Runner of type hosted even after multiple attempts"}
notice = {"annotation_level": "notice", "message": "Due to capacity constraints, jobs targeting macOS arm64 runners may experience longer queue times."}


def check(directory, label, expected="stop", attempt=1, notes=(failure, notice), stale=False, other="success", **changes):
    run = dict(id=11, head_sha="a" * 40, status="completed", conclusion="failure", run_attempt=attempt)
    job = dict(id=22, head_sha=run["head_sha"], status="completed", conclusion="cancelled", run_attempt=attempt,
               steps=[], runner_id=0, runner_name="", labels=["macos-26"], check_run_url="checks/33",
               name="Testing aarch64-apple-darwin")
    job.update(changes)
    jobs = [job, dict(name="management", conclusion="skipped"), dict(name="scope", conclusion="success"),
            dict(name="Testing x86_64-pc-windows-msvc", conclusion=other),
            dict(name="Testing x86_64-unknown-linux-gnu", conclusion="success")]
    event = directory / "event.json"
    event.write_text(json.dumps({"workflow_run": run}))
    env = dict(GITHUB_EVENT_PATH=str(event), GITHUB_REPOSITORY="fixture/testing", GITHUB_STEP_SUMMARY=str(directory / "summary"))
    replies = [dict(jobs=jobs), notes, dict(run, run_attempt=attempt + int(stale))]
    with patch.dict(os.environ, env), patch.object(subprocess, "check_output", side_effect=list(map(json.dumps, replies))), \
            patch.object(subprocess, "run") as post, contextlib.redirect_stdout(io.StringIO()) as output:
        try:
            exec(body, {})
        except SystemExit as result:
            assert result.code == int(expected == "blocked"), label
        else:
            raise AssertionError(label)
        assert ("BLOCKED" in output.getvalue()) == (expected == "blocked")
        if expected == "retry":
            post.assert_called_once_with(["gh", "api", "--method", "POST", "repos/fixture/testing/actions/jobs/22/rerun"], check=True)
        else:
            post.assert_not_called()
    print("PASS", label)


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    check(root, "first", "retry")
    check(root, "second", "retry", attempt=2)
    check(root, "exhaustion", "blocked", attempt=3)
    check(root, "manual attempts", "blocked", attempt=4)
    check(root, "build failure", conclusion="failure")
    check(root, "configuration failure", other="failure")
    check(root, "started", steps=[{"name": "checkout"}])
    check(root, "assigned", runner_id=27)
    check(root, "cancelled manually", notes=[])
    check(root, "no capacity notice", notes=[failure])
    check(root, "no acquisition failure", notes=[notice])
    check(root, "stale", stale=True)
    check(root, "other host", labels=["windows-2025"])
    check(root, "other revision", head_sha="b" * 40)
