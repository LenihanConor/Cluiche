"""pipeline.toml parsing and typed config dataclasses."""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

import toml

VALID_STAGES = {"compile-code", "reflect", "build-assets", "deploy", "static-analysis"}
TOML_FILENAME = "pipeline.toml"

_DEFAULT_BGFX_BACKENDS = ["dx11", "dx12", "vulkan"]
_DEFAULT_BGFX_SOURCE_ROOTS = ["Dia/DiaBgfx/Shaders"]
_DEFAULT_BGFX_OUTPUT_ROOT = "Cluiche/out/$(AppName)/shaders"
_DEFAULT_BGFX_SHADERC_PATH = "External/bgfx/tools/shaderc.exe"


class PipelineConfigError(Exception):
    pass


@dataclass
class BgfxShadersConfig:
    backends: list[str] = field(default_factory=lambda: list(_DEFAULT_BGFX_BACKENDS))
    source_roots: list[str] = field(default_factory=lambda: list(_DEFAULT_BGFX_SOURCE_ROOTS))
    # Deprecated: kept for backward compat; loader maps source_root -> source_roots
    source_root: str = ""
    output_root: str = _DEFAULT_BGFX_OUTPUT_ROOT
    shaderc_path: str = _DEFAULT_BGFX_SHADERC_PATH


@dataclass
class GlobalConfig:
    default_config: str = "Debug"
    default_platform: str = "x64"
    default_target: str = "googletest"
    msbuild_path: Optional[str] = None


@dataclass
class ProtoConfig:
    proto_dir: str = "Dia/DiaDebugProtocol/proto"
    output_dir: str = "Dia/DiaDebugProtocol/proto/generated"
    language: str = "cpp"
    protoc_path: Optional[str] = None


@dataclass
class DeployFile:
    src: str
    dest: str


@dataclass
class DeployUiBuild:
    cwd: str
    cmd: str


@dataclass
class DeployConfig:
    files: list[DeployFile] = field(default_factory=list)
    ui_builds: list[DeployUiBuild] = field(default_factory=list)


@dataclass
class BuildDepsConfig:
    protobuf: bool = False
    cef_wrapper: bool = False
    bgfx_shaders: bool = False
    # App whose shader root the cook writes to; empty = the target's own app_name. googletest cooks into
    # CluicheTest's root because the GPU golden tests load shaders from there (Dia::Bgfx::Testing::ShaderRoot).
    bgfx_shaders_app: str = ""


LAYERS = ("dia", "draoi", "cow", "cluiche")


@dataclass
class TestSuite:
    """One GoogleTest exe of a test target (DiaTestSuites)."""
    __test__ = False  # not a pytest class

    name: str
    project: str
    exe: str
    layers: list[str] = field(default_factory=list)
    tests_dir: str = ""
    owns: list[str] = field(default_factory=list)
    deploy: list[DeployFile] = field(default_factory=list)


@dataclass
class TargetConfig:
    project: str
    app_name: str = ""
    exe: str = ""
    launchable: bool = False
    stages: list[str] = field(default_factory=list)
    deploy: DeployConfig = field(default_factory=DeployConfig)
    build_deps: BuildDepsConfig = field(default_factory=BuildDepsConfig)
    full_suite_config: str = "Debug"
    hidden: bool = False
    suites: list[TestSuite] = field(default_factory=list)

    @property
    def shader_app_name(self) -> str:
        """App name whose assets/shaders the bgfx cook writes to."""
        return self.build_deps.bgfx_shaders_app or self.app_name

    def suite_for_out_dir(self, repo_root, build_config: str, out_dir) -> "TestSuite | None":
        """The suite whose exe directory is `out_dir` (MSBuild $(TargetDir) of its project)."""
        import os
        want = os.path.normcase(os.path.normpath(str(out_dir)))
        for suite in self.suites:
            exe_dir = (Path(repo_root) / suite.exe.format(config=build_config)).parent
            if os.path.normcase(os.path.normpath(str(exe_dir))) == want:
                return suite
        return None

    def effective_suites(self) -> list[TestSuite]:
        """The declared suites, or one implicit suite built from the target's own keys."""
        if self.suites:
            return self.suites
        return [TestSuite(
            name=Path(self.exe).stem if self.exe else (self.app_name or ""),
            project=self.project,
            exe=self.exe,
            layers=list(LAYERS),
            deploy=list(self.deploy.files),
        )]


@dataclass
class PipelineConfig:
    global_cfg: GlobalConfig
    proto: ProtoConfig
    targets: dict[str, TargetConfig]
    bgfx_shaders: BgfxShadersConfig = field(default_factory=BgfxShadersConfig)

    def select_layers(self, target: str, layers: "set[str] | None") -> "PipelineConfig":
        """A copy of this config whose `target` keeps only the suites covering `layers`.

        None keeps everything (returns self). Stages then loop over `effective_suites()`."""
        if layers is None:
            return self
        t = self.targets[target]
        if not t.suites:
            raise PipelineConfigError(
                f"--layer only applies to targets with test suites; '{target}' has no suites")
        picked = select_suites(t.suites, layers)
        if not picked:
            raise PipelineConfigError(
                f"no suite of target '{target}' covers layer(s): {', '.join(sorted(layers))} "
                f"(suites: {', '.join(s.name + ' [' + '/'.join(s.layers) + ']' for s in t.suites)})")
        import dataclasses
        return dataclasses.replace(
            self, targets={**self.targets, target: dataclasses.replace(t, suites=picked)})

    def select_suites_by_name(self, target: str, names) -> "PipelineConfig":
        """A copy of this config whose `target` keeps only the suites called `names` (filter routing)."""
        import dataclasses
        t = self.targets[target]
        wanted = set(names)
        return dataclasses.replace(
            self, targets={**self.targets, target: dataclasses.replace(
                t, suites=[s for s in t.suites if s.name in wanted])})


def load_pipeline_config(repo_root: Path) -> PipelineConfig:
    path = repo_root / TOML_FILENAME
    if not path.exists():
        raise PipelineConfigError(f"pipeline.toml not found at {path}")

    try:
        raw = toml.load(str(path))
    except toml.TomlDecodeError as e:
        raise PipelineConfigError(f"pipeline.toml parse error: {e}") from e

    g = raw.get("global", {})
    global_cfg = GlobalConfig(
        default_config=g.get("default_config", "Debug"),
        default_platform=g.get("default_platform", "x64"),
        default_target=g.get("default_target", "googletest"),
        msbuild_path=g.get("msbuild_path"),
    )

    p = raw.get("proto", {})
    proto = ProtoConfig(
        proto_dir=p.get("proto_dir", "Dia/DiaDebugProtocol/proto"),
        output_dir=p.get("output_dir", "Dia/DiaDebugProtocol/proto/generated"),
        language=p.get("language", "cpp"),
        protoc_path=p.get("protoc_path"),
    )

    bs = raw.get("bgfx_shaders", {})
    # Backward-compatible: prefer source_roots list, fall back to source_root string
    raw_roots = bs.get("source_roots")
    if raw_roots is None:
        legacy = bs.get("source_root")
        raw_roots = [legacy] if legacy else list(_DEFAULT_BGFX_SOURCE_ROOTS)
    bgfx_shaders_cfg = BgfxShadersConfig(
        backends=bs.get("backends", list(_DEFAULT_BGFX_BACKENDS)),
        source_roots=raw_roots,
        output_root=bs.get("output_root", _DEFAULT_BGFX_OUTPUT_ROOT),
        shaderc_path=bs.get("shaderc_path", _DEFAULT_BGFX_SHADERC_PATH),
    )

    targets: dict[str, TargetConfig] = {}
    for name, traw in raw.get("targets", {}).items():
        stages = traw.get("stages", [])
        invalid = [s for s in stages if s not in VALID_STAGES]
        if invalid:
            raise PipelineConfigError(
                f"pipeline.toml: target '{name}' has unknown stage(s): {', '.join(invalid)}"
            )
        dep_raw = traw.get("deploy", {})
        dep_files = [DeployFile(src=f["src"], dest=f["dest"]) for f in dep_raw.get("files", [])]
        dep_ui_builds = [DeployUiBuild(cwd=b["cwd"], cmd=b["cmd"]) for b in dep_raw.get("ui_builds", [])]
        bd_raw = traw.get("build_deps", {})
        build_deps = BuildDepsConfig(
            protobuf=bd_raw.get("protobuf", False),
            cef_wrapper=bd_raw.get("cef_wrapper", False),
            bgfx_shaders=bd_raw.get("bgfx_shaders", False),
            bgfx_shaders_app=bd_raw.get("bgfx_shaders_app", ""),
        )
        suites = _parse_suites(name, traw)
        if suites and "project" in traw:
            raise PipelineConfigError(
                f"pipeline.toml: target '{name}' sets both 'project' and 'suites'; "
                f"a target with suites takes each project from its suite"
            )
        targets[name] = TargetConfig(
            project=suites[0].project if suites else traw["project"],
            app_name=traw.get("app_name", name),
            exe=traw.get("exe", suites[0].exe if suites else ""),
            launchable="exe" in traw or "app_name" in traw or bool(suites),
            stages=stages,
            deploy=DeployConfig(files=dep_files, ui_builds=dep_ui_builds),
            build_deps=build_deps,
            full_suite_config=traw.get("full_suite_config", "Debug"),
            hidden=traw.get("hidden", False),
            suites=suites,
        )

    return PipelineConfig(global_cfg=global_cfg, proto=proto, targets=targets, bgfx_shaders=bgfx_shaders_cfg)


def _parse_suites(target_name: str, traw: dict) -> list[TestSuite]:
    suites: list[TestSuite] = []
    for sname, sraw in traw.get("suites", {}).items():
        for key in ("project", "exe", "layers"):
            if key not in sraw:
                raise PipelineConfigError(
                    f"pipeline.toml: suite '{sname}' of target '{target_name}' is missing '{key}'"
                )
        bad = [l for l in sraw["layers"] if l not in LAYERS]
        if bad:
            raise PipelineConfigError(
                f"pipeline.toml: suite '{sname}' has unknown layer(s): {', '.join(bad)} "
                f"(valid: {', '.join(LAYERS)})"
            )
        dep = sraw.get("deploy", {})
        suites.append(TestSuite(
            name=sname,
            project=sraw["project"],
            exe=sraw["exe"],
            layers=list(sraw["layers"]),
            tests_dir=sraw.get("tests_dir", ""),
            owns=list(sraw.get("owns", [])),
            deploy=[DeployFile(src=f["src"], dest=f["dest"]) for f in dep.get("files", [])],
        ))
    return suites


def expand_layers(values) -> "set[str] | None":
    """Turn repeated/comma `--layer` values into a layer set.

    Returns None when no value is given (meaning: select every suite)."""
    requested: set[str] = set()
    unknown: list[str] = []
    for value in values or ():
        for part in str(value).split(","):
            layer = part.strip().lower()
            if not layer:
                continue
            if layer not in LAYERS:
                unknown.append(layer)
                continue
            requested.add(layer)
    if unknown:
        raise PipelineConfigError(
            f"unknown layer(s): {', '.join(unknown)}. Valid layers: {', '.join(LAYERS)}"
        )
    return requested or None


def select_suites(suites: list[TestSuite], layers: "set[str] | None") -> list[TestSuite]:
    """Suites that list any requested layer, in declaration order. None selects all."""
    if layers is None:
        return list(suites)
    return [s for s in suites if layers.intersection(s.layers)]


def _norm(path: str) -> str:
    return path.replace("\\", "/").strip("/").lower()


def suite_for_path(suites: list[TestSuite], repo_rel_path: str) -> "TestSuite | None":
    """The suite whose `owns` has the longest folder-prefix match for a repo-relative path."""
    target = _norm(repo_rel_path)
    best: "TestSuite | None" = None
    best_len = -1
    for suite in suites:
        for root in suite.owns:
            r = _norm(root)
            if (target == r or target.startswith(r + "/")) and len(r) > best_len:
                best, best_len = suite, len(r)
    return best


def resolve_target_exe(target: TargetConfig) -> str | None:
    """Repo-relative exe path template (with a {config} placeholder), or None if not launchable."""
    if not target.launchable:
        return None
    if target.exe:
        return target.exe
    return f"Cluiche/bin/{target.app_name}/{{config}}/x64/{target.app_name}.exe"


def launchable_targets(config: PipelineConfig) -> list[str]:
    """Names of targets that produce an executable (set `exe` or `app_name` in pipeline.toml)."""
    return [name for name, t in config.targets.items() if t.launchable]

