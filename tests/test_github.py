import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "hub"))

from buddy_hub.github_watch import GitHubWatch, parse  # noqa: E402


def data(reviews=(), mine=()):
    return {
        "viewer": {"login": "me", "pullRequests": {"nodes": [
            {"number": n, "title": t, "url": "", "repository": {"name": r},
             "commits": {"nodes": [{"commit": {"statusCheckRollup": {"state": st} if st else None}}]}}
            for r, n, t, st in mine]}},
        "search": {"issueCount": len(reviews), "nodes": [
            {"number": n, "title": t, "url": "", "repository": {"name": r}} for r, n, t in reviews]},
    }


def test_parse_keeps_only_failing_prs():
    d = parse(data(reviews=[("ehr-backend", 2980, "Fix")],
                   mine=[("ellamd-api", 3365, "Bump", "FAILURE"), ("docs", 7, "Typo", None), ("api", 8, "Ok", "SUCCESS")]))
    assert list(d["reviews"]) == ["ehr-backend#2980"]
    assert list(d["failing"]) == ["ellamd-api#3365"]


def test_only_changes_become_notices():
    w = GitHubWatch()
    assert w.update(parse(data(reviews=[("a", 1, "Old")], mine=[("b", 2, "Red", "FAILURE")]))) == []  # baseline
    assert w.counts() == {"reviews": 1, "failing": 1}
    notices = w.update(parse(data(reviews=[("a", 1, "Old"), ("c", 3, "New one")],
                                  mine=[("b", 2, "Red", "FAILURE"), ("d", 4, "Broke", "ERROR")])))
    assert notices == ["PR 3 do c pede sua revisão: New one", "O CI do seu PR 4 (d) falhou: Broke"]
    assert w.update(parse(data())) == []  # things going away are not notices


def mine_with_commit(r, n, t, state, oid):
    d = data(mine=[(r, n, t, state)])
    d["viewer"]["pullRequests"]["nodes"][0]["commits"]["nodes"][0]["commit"]["oid"] = oid
    return d


def test_a_pr_coming_back_is_not_news():
    w = GitHubWatch()
    w.update(parse(data()))  # baseline
    assert w.update(parse(data(reviews=[("a", 1, "Fix")]))) == ["PR 1 do a pede sua revisão: Fix"]
    assert w.update(parse(data())) == []  # GitHub's search dropped it for a poll...
    assert w.update(parse(data(reviews=[("a", 1, "Fix")]))) == []  # ...and it came back


def test_a_red_ci_is_told_once_per_commit():
    w = GitHubWatch()
    w.update(parse(data()))
    assert len(w.update(parse(mine_with_commit("b", 2, "Red", "FAILURE", "c1")))) == 1
    assert w.update(parse(mine_with_commit("b", 2, "Red", "PENDING", "c1"))) == []  # re-run
    assert w.update(parse(mine_with_commit("b", 2, "Red", "FAILURE", "c1"))) == []  # red again, same commit
    assert len(w.update(parse(mine_with_commit("b", 2, "Red", "FAILURE", "c2")))) == 1  # a new commit broke it


def test_a_backlog_is_one_summary():
    from buddy_hub.app import backlog_summary

    assert backlog_summary(["github"] * 5 + ["jira", "jira"]) == "Enquanto você estava fora: 5 avisos do GitHub e 2 do Jira."
    assert backlog_summary(["slack", "github", "jira"]) == "Enquanto você estava fora: 1 aviso do Slack, 1 do GitHub e 1 do Jira."
