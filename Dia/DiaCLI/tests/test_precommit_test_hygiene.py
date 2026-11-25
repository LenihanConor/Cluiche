from dia_cli.commands.docs.precommit_cmd import _check_test_hygiene


def _f(tmp_path, rel, body):
    p = tmp_path / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(body, encoding="utf-8")
    return p


def _all(_f):
    return None  # None = scan whole file


def test_flags_each_pattern_in_tests_dir(tmp_path):
    p = _f(tmp_path, "Dia/DiaX/Tests/A.cpp",
           "TEST(A, DISABLED_b) {}\nTEST(A, c) { SUCCEED(); }\nTEST(A, d) { GTEST_SKIP(); }\n// Test removed\n")
    issues = _check_test_hygiene([p], added_lines=_all)
    assert len(issues) == 4 and all(i[2] for i in issues)


def test_ignores_non_test_paths(tmp_path):
    p = _f(tmp_path, "Dia/DiaX/Src/A.cpp", "// Test removed\nDISABLED_x\n")
    assert _check_test_hygiene([p], added_lines=_all) == []


def test_succeed_with_message_is_not_bare(tmp_path):
    p = _f(tmp_path, "Dia/DiaX/Tests/A.cpp", "SUCCEED() << \"why\";\n")
    assert _check_test_hygiene([p], added_lines=_all) == []


def test_only_added_lines_are_checked(tmp_path):
    p = _f(tmp_path, "Dia/DiaX/Tests/A.cpp", "DISABLED_old\nfine\nDISABLED_new\n")
    issues = _check_test_hygiene([p], added_lines=lambda f: {3})
    assert [i[0] for i in issues] == ["A.cpp:3"]
