"""dynamic_cast is a hard fail in non-test CoW code: CoW.exe builds with RuntimeTypeInfo=false (CoWTests has it on), so a
dynamic_cast passes the tests and throws std::__non_rtti_object in the game."""
from dia_cli.commands.docs.precommit_cmd import _check_forbidden_patterns


def _f(tmp_path, rel, body):
    p = tmp_path / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(body, encoding="utf-8")
    return p


def _rtti(issues):
    return [i for i in issues if "RTTI" in i[1]]


def test_flags_dynamic_cast_in_cow_game_code(tmp_path):
    p = _f(tmp_path, "Cluiche/CoW/Modules/X/X.cpp", "auto* m = dynamic_cast<Foo*>(bar);\n")
    issues = _rtti(_check_forbidden_patterns([p]))
    assert len(issues) == 1 and issues[0][0] == "X.cpp:1" and issues[0][2] is True


def test_flags_dynamic_cast_in_cow_shared_headers(tmp_path):
    p = _f(tmp_path, "Cluiche/CoW/Shared/Y/Y.h", "\n\nreturn dynamic_cast< const Foo* >(p);\n")
    assert [i[0] for i in _rtti(_check_forbidden_patterns([p]))] == ["Y.h:3"]


def test_ignores_cow_tests_and_testing_helpers(tmp_path):
    a = _f(tmp_path, "Cluiche/CoW/Tests/Weather/TestA.cpp", "dynamic_cast<Foo*>(p);\n")
    b = _f(tmp_path, "Cluiche/CoW/Modules/X/Testing/Fake.h", "dynamic_cast<Foo*>(p);\n")
    assert _rtti(_check_forbidden_patterns([a, b])) == []


def test_ignores_projects_built_with_rtti(tmp_path):
    p = _f(tmp_path, "Cluiche/CluicheTest/Modules/A.cpp", "dynamic_cast<Foo*>(p);\n")
    assert _rtti(_check_forbidden_patterns([p])) == []


def test_windows_separators_are_scoped_too(tmp_path):
    p = _f(tmp_path, "Cluiche/CoW/Modules/X/X.cpp", "dynamic_cast<Foo*>(p);\n")
    windows = type(p)(str(p).replace("/", "\\"))
    assert len(_rtti(_check_forbidden_patterns([windows]))) == 1
