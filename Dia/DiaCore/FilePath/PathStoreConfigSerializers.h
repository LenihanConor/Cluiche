#pragma once
// =============================================================================
// PathStoreConfigSerializers.h
// serialize() free functions for the PathStoreConfig types (AliasPathConfigTuple,
// AliasAppendPathConfig, PathStoreConfigFragment, PathStoreConfig).
// PathStoreConfig.h declares them as template friends. Kept beside the types
// so DiaCore Reflect does not depend on FilePath (moved from
// Reflect/DiaCoreSerializers.h 2026-12-14).
// =============================================================================

#include "DiaCore/Reflect/ReflectMacros.h"
#include "DiaCore/Reflect/DiaCoreSerializers.h"
#include "DiaCore/FilePath/PathStoreConfig.h"

namespace Dia::Core {

// -----------------------------------------------------------------------------
// AliasPathConfigTuple  — mAlias (String32), mPath (Path::String = String256)
// -----------------------------------------------------------------------------
DIA_SERIALIZE(AliasPathConfigTuple, 1)
    DIA_FIELD(mAlias)
    DIA_FIELD(mPath)
DIA_SERIALIZE_END

// -----------------------------------------------------------------------------
// AliasAppendPathConfig — mAlias, mBaseAlias (String32), mPathAppend (String256)
// -----------------------------------------------------------------------------
DIA_SERIALIZE(AliasAppendPathConfig, 1)
    DIA_FIELD(mAlias)
    DIA_FIELD(mBaseAlias)
    DIA_FIELD(mPathAppend)
DIA_SERIALIZE_END

// -----------------------------------------------------------------------------
// PathStoreConfigFragment — mBaseAlias, mFileName (String32), mPathAppend (String256)
// -----------------------------------------------------------------------------
DIA_SERIALIZE(PathStoreConfigFragment, 1)
    DIA_FIELD(mBaseAlias)
    DIA_FIELD(mFileName)
    DIA_FIELD(mPathAppend)
DIA_SERIALIZE_END

// -----------------------------------------------------------------------------
// PathStoreConfig — three DynamicArrayC members of the above types
// -----------------------------------------------------------------------------
DIA_SERIALIZE(PathStoreConfig, 1)
    DIA_FIELD(mAliasPathTupleArray)
    DIA_FIELD(mAliasAppendPathArray)
    DIA_FIELD(mPathStoreConfigFragmentArray)
DIA_SERIALIZE_END

}  // namespace Dia::Core
