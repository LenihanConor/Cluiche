---
include: conditional
---

# Tech Standards

## Language & Runtime

**Language**: C++ (C++11 minimum, C++14 features used where available)  
**Compiler**: MSVC (Microsoft Visual C++)  
**Platform**: Windows 10+ (x64)  
**Build System**: MSBuild via Visual Studio project files (`.vcxproj`)

## Frameworks

**Window & Input**: SDL3  
**Rendering**: bgfx (D3D11 default; 2D via DiaBgfx, 3D via DiaBgfx3D)  
**JSON Parsing**: jsoncpp (wrapped in `DiaCore/Json/`)  
**Web UI/Visualization**: VisJS (for debugging/visualization tools)  
**Testing**: Google Test (C++ testing framework)  
**Module Analysis**: Custom Python tooling (`Tools/dia_modules.py`)

## Testing

- **Framework**: Google Test
- **Location**: one suite per layer: `Dia/Tests/DiaTests/`, `Draoi/Tests/DraoiTests/`, `Cluiche/CoW/Tests/`, `Cluiche/Tests/CluicheTests/` (see docs/reference/testing/writing-tests-guide.md)
- **Coverage requirement**: All public APIs should have unit tests; critical paths require integration tests
- **Thread Safety**: Dedicated thread safety tests for multi-threaded components

### Test Organization

- Unit tests per module in `Tests/UnitTests/`
- Google Test suites per layer (see the layer table in the writing-tests guide)
- DiaInput has comprehensive Google Test coverage (see `docs/reference/testing/diainput-google-tests-summary.md`)

## Code Style

- **Formatter**: Manual (no automated formatter currently)
- **Linter**: Visual Studio static analysis (enabled in project settings)
- **Max line length**: 120 characters (soft guideline)
- **Indentation**: Tabs preferred (consistent with existing codebase)
- **Braces**: Opening brace on same line for functions; K&R style encouraged

## Naming Conventions

| Thing | Convention | Example |
|-------|-----------|---------|
| **Files** | PascalCase matching class name | `ProcessingUnit.h`, `DynamicArray.cpp` |
| **Namespaces** | PascalCase with `Dia::` prefix | `Dia::Core::`, `Dia::Maths::`, `Dia::Application::` |
| **Classes** | PascalCase | `ProcessingUnit`, `ComponentFactory`, `Vector2D` |
| **Interfaces** | PascalCase with `I` prefix | `IComponent`, `IComponentFactory`, `ICanvas` |
| **Member Variables** | camelCase with `m` prefix | `mCurrentPhase`, `mModuleTable`, `mVertexCount` |
| **Functions/Methods** | PascalCase | `GetCurrentPhase()`, `TransitionPhase()`, `Initialize()` |
| **Constants** | `k` prefix | `kUniqueId`, `kMaxSize`, `kDefaultCapacity` |
| **Static Members** | `s` prefix | `sInstance`, `sRegistry` |
| **Template Parameters** | PascalCase | `template<class T>`, `template<typename DataType>` |

### Module File Naming

- Architecture docs: `dia.[parent].[module].architecture.module.md`
- Example: `dia.core.containers.architecture.module.md`

## Git Workflow

- **Branch format**: `feature/<feature-name>`, `bugfix/<issue-description>`, `docs/<doc-update>`
- **Primary branch**: `master` (production/main branch)
- **Development branch**: `Development` (active development)
- **Commit style**: Imperative mood, descriptive ("Add X", "Fix Y", "Refactor Z")
- **Co-authoring**: Include `Co-Authored-By: Claude Sonnet 4.6 <noreply@anthropic.com>` when applicable
- **PR requirements**: 
  - All tests passing
  - No uncommitted debug code
  - Architecture docs updated if module structure changes
  - Spec approved before implementation (for new features)

### Commit Messages

```
Add comprehensive Google Test suite for DiaInput

- Implement EventManager tests covering subscription and dispatch
- Add KeyboardState tests for key tracking
- Verify thread safety for event queue
- Document test coverage in diainput-google-tests-summary.md

Co-Authored-By: Claude Sonnet 4.6 <noreply@anthropic.com>
```

## Deprecated Code

The `Dia/DiaCore/Deprecated/` folder contains old implementations that are **not compiled**:
- Old `CollectionShit/` utilities → Use `Architecture/` instead
- Old `LinkLists/` → Use `Containers/LinkList/` instead

These files are kept for historical reference only. Do not use or reference deprecated code in new work.
