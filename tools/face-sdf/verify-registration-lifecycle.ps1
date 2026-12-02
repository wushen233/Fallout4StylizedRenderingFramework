param(
    [string] $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\.."))
)

$ErrorActionPreference = "Stop"

$featureHeader = Get-Content -Raw (Join-Path $RepositoryRoot "src\Feature.h")
$faceHeader = Get-Content -Raw (Join-Path $RepositoryRoot "features\FaceSDF\src\FaceSdf.h")
$faceSource = Get-Content -Raw (Join-Path $RepositoryRoot "features\FaceSDF\src\FaceSdf.cpp")

$baseDeclarations = [regex]::Matches($featureHeader, '(?m)^\s*std::atomic_bool\s+_registrationsReady\s*\{\s*false\s*\};\s*$').Count
$derivedDeclarations = [regex]::Matches($faceHeader, '(?m)^\s*std::atomic_bool\s+_registrationsReady\s*\{\s*false\s*\};\s*$').Count
$qualifiedUses = [regex]::Matches($faceSource, 'ShaderInjectionFeature::_registrationsReady\.(?:store|load)\(').Count
$unqualifiedUses = [regex]::Matches($faceSource, '(?<!ShaderInjectionFeature::)_registrationsReady\.(?:store|load)\(').Count

if ($baseDeclarations -ne 1) {
    throw "Expected exactly one base registration-state declaration, found $baseDeclarations."
}
if ($derivedDeclarations -ne 0) {
    throw "FaceSDF must not shadow ShaderInjectionFeature::_registrationsReady."
}
if ($qualifiedUses -ne 3) {
    throw "Expected three explicitly qualified FaceSDF registration-state uses, found $qualifiedUses."
}
if ($unqualifiedUses -ne 0) {
    throw "FaceSDF contains unqualified registration-state access."
}
if ($faceSource -notmatch 'shader_registration=succeeded') {
    throw "FaceSDF initialization summary log is missing."
}

Write-Output "FaceSDF registration lifecycle static check passed."
