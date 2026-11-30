# Local, reversible test-checkout integration. Does not touch Extern or GitHub.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$AC,
    [Parameter(Mandatory=$true)][string]$Report,
    [string]$BuildDirectory
)
$ErrorActionPreference='Stop'
if (!$BuildDirectory) { $BuildDirectory = Join-Path $PSScriptRoot '..\build-x64' }
$AC=(Resolve-Path -LiteralPath $AC).Path
if ((Split-Path -Leaf $AC) -ne 'AC_work-editor-test') { throw 'Only AC_work-editor-test is supported.' }
$build=(Resolve-Path -LiteralPath $BuildDirectory).Path
$client=Join-Path $AC 'metin2_client\Srcs\Client'
$we=Join-Path $client 'WorldEditor'
$overlay=Join-Path $AC 'amphy-speedtree41-overlay'
if (Test-Path -LiteralPath $overlay) { throw 'Overlay already exists; restore or inspect it first.' }
if (!(Test-Path -LiteralPath (Join-Path $we 'WorldEditor.vcxproj'))) { throw 'Existing staged x64 WorldEditor is required.' }
if (Get-Process -Name 'WorldEditor_Debug_x64' -ErrorAction SilentlyContinue) { throw 'Close WorldEditor before applying.' }
$summary=Get-Content -LiteralPath $Report -Raw | ConvertFrom-Json
if ($summary.schema -ne 1 -or $summary.configuration -ne 'Debug' -or
    $summary.passed -ne $true -or $summary.failed -ne 0 -or
    $summary.missingCinnamonfern -ne 0 -or $summary.fileCount -lt 87 -or
    @($summary.seeds) -notcontains 1 -or
    $summary.total -ne (2*$summary.fileCount*@($summary.seeds).Count)) {
    throw 'Require a successful Debug corpus report with at least 87 models, all ferns and seed 1.'
}
$lib=Join-Path $build 'Debug\SpeedTreeRT.lib'
$include=Join-Path $build 'legacy\include'
foreach ($item in @(
    @{path=$lib; hash=$summary.librarySHA256},
    @{path=(Join-Path $build 'Debug\amphy-speedtree-test.exe'); hash=$summary.nativeSHA256},
    @{path=(Join-Path $build 'Debug\amphy-speedtree-legacy-test.exe'); hash=$summary.legacySHA256},
    @{path=(Join-Path $include 'SpeedTreeRT.h'); hash=$summary.headerSHA256},
    @{path=(Join-Path $include 'SpeedTree41Native.h'); hash=$summary.nativeHeaderSHA256}
)) {
    if ((Get-FileHash -LiteralPath $item.path -Algorithm SHA256).Hash -ne $item.hash) {
        throw "Build differs from tested corpus: $($item.path)"
    }
}
$rows=@(Import-Csv -LiteralPath (Join-Path (Split-Path -Parent $Report) 'corpus.csv'))
if ($rows.Count -ne $summary.total -or @($rows | Where-Object Status -ne 'PASS').Count) { throw 'Incomplete corpus report.' }
foreach ($g in ($rows | Group-Object Path)) {
    if ((Get-FileHash -LiteralPath $g.Name -Algorithm SHA256).Hash -ne $g.Group[0].SHA256) {
        throw "Asset changed since test: $($g.Name)"
    }
}
$enc=[Text.Encoding]::GetEncoding(28591)
$changes=@{}
function Read-Local([string]$Path) { [IO.File]::ReadAllText($Path,$enc) }
function Replace-Once([string]$Source,[string]$Old,[string]$New) {
    if ([regex]::Matches($Source,[regex]::Escape($Old)).Count -ne 1) {
        throw "Expected unique source anchor: $Old"
    }
    $Source.Replace($Old,$New)
}
$wrapper=Join-Path $client 'SpeedTreeLib\SpeedTreeWrapper.cpp'
$source=Read-Local $wrapper
$nl=if($source.Contains([string][char]13+[char]10)){[string][char]13+[char]10}else{[string][char]10}
# The old renderer allocated only LOD 0 indices and assumed every lower LOD
# is a prefix. Store each actual strip at its own offset instead.
$start=$source.IndexOf('        unsigned int unNumLodLevels = m_pSpeedTree->GetNumBranchLodLevels();')
if ($start -lt 0) { throw 'Branch buffer start anchor changed.' }
$last='        m_pBranchIndexBuffer->Unlock();'
$end=$source.IndexOf($last,$start)
if ($start -lt 0 -or $end -lt $start) { throw 'Branch buffer anchor changed.' }
$replacement=@'
        unsigned int unNumLodLevels = m_pSpeedTree->GetNumBranchLodLevels();
        m_pBranchIndexCounts = new unsigned short[unNumLodLevels]{};
        std::vector<unsigned short> allLodIndices;
        for (unsigned int i = 0; i < unNumLodLevels; ++i)
        {
            m_pSpeedTree->GetGeometry(*m_pGeometryCache, SpeedTree_BranchGeometry, i);
            if (pBranches->m_usNumStrips > 0)
            {
                const auto count = pBranches->m_pStripLengths[0];
                m_pBranchIndexCounts[i] = count;
                allLodIndices.insert(allLodIndices.end(), pBranches->m_pStrips[0],
                                     pBranches->m_pStrips[0] + count);
            }
        }
        m_pSpeedTree->GetGeometry(*m_pGeometryCache, SpeedTree_BranchGeometry, 0);
        if (!allLodIndices.empty())
        {
            if (allLodIndices.size() > UINT_MAX / sizeof(unsigned short))
                throw std::runtime_error("Branch LOD index buffer too large");
            const UINT bytes = static_cast<UINT>(allLodIndices.size() * sizeof(unsigned short));
            if (FAILED(ms_lpd3dDevice->CreateIndexBuffer(bytes, D3DUSAGE_WRITEONLY,
                D3DFMT_INDEX16, D3DPOOL_DEFAULT, &m_pBranchIndexBuffer, nullptr)))
                throw std::runtime_error("Cannot create branch LOD index buffer");
            unsigned short* pIndexBuffer = nullptr;
            if (FAILED(m_pBranchIndexBuffer->Lock(0, 0, reinterpret_cast<void**>(&pIndexBuffer), 0)))
                throw std::runtime_error("Cannot lock branch LOD index buffer");
            memcpy(pIndexBuffer, allLodIndices.data(), bytes);
            m_pBranchIndexBuffer->Unlock();
        }
'@
$source=$source.Substring(0,$start)+($replacement -replace '\r?\n',$nl)+$source.Substring($end+$last.Length)
$oldDraw='STATEMANAGER.DrawIndexedPrimitive(D3DPT_TRIANGLESTRIP, 0, m_pGeometryCache->m_sBranches.m_usVertexCount, 0, m_pBranchIndexCounts[m_pGeometryCache->m_sBranches.m_nDiscreteLodLevel] - 2, 0);'
$newDraw=@'
UINT lodStart = 0;
            for (int i = 0; i < m_pGeometryCache->m_sBranches.m_nDiscreteLodLevel; ++i)
                lodStart += m_pBranchIndexCounts[i];
            STATEMANAGER.DrawIndexedPrimitive(D3DPT_TRIANGLESTRIP, 0, m_pGeometryCache->m_sBranches.m_usVertexCount, lodStart, m_pBranchIndexCounts[m_pGeometryCache->m_sBranches.m_nDiscreteLodLevel] - 2, 0);
'@
$source=Replace-Once $source $oldDraw ($newDraw -replace '\r?\n',$nl)
$source=Replace-Once $source 'pInstance->m_pSpeedTree = m_pSpeedTree->MakeInstance();' ('SAFE_DELETE(pInstance->m_pSpeedTree);'+$nl+'    pInstance->m_pSpeedTree = m_pSpeedTree->MakeInstance();')
$source=Replace-Once $source 'new LPDIRECT3DVERTEXBUFFER9[m_usNumLeafLods];' 'new LPDIRECT3DVERTEXBUFFER9[m_usNumLeafLods]{};'
$source=Replace-Once $source 'new LPDIRECT3DINDEXBUFFER9[m_unNumFrondLods];' 'new LPDIRECT3DINDEXBUFFER9[m_unNumFrondLods]{};'
$source=Replace-Once $source 'new unsigned short[m_unNumFrondLods];' 'new unsigned short[m_unNumFrondLods]{};'
$source=Replace-Once $source '#include <stdlib.h>' ('#include <stdlib.h>'+$nl+'#include <climits>'+$nl+'#include <stdexcept>')
# Protect LoadTree against an unsupported SDK asset or failed buffer setup.
$source=Replace-Once $source 'SetupBuffers();' ('try { SetupBuffers(); }'+$nl+'        catch (const std::exception& e) { TraceError("SpeedTree41 buffer setup: %s", e.what()); return false; }')
# Destructor must use initialized pointers, not call geometry on partially-built trees.
$oldLeaf='m_pSpeedTree->GetGeometry(*m_pGeometryCache, SpeedTree_LeafGeometry, -1, -1, i);'
$oldPattern=[regex]::Escape($oldLeaf)+'\r?\n\s*\r?\n\s*if \(m_pGeometryCache->m_sLeaves0.m_usLeafCount > 0\)\r?\n\s*SAFE_RELEASE\(m_pLeafVertexBuffer\[i\]\);'
if ([regex]::Matches($source,$oldPattern).Count -ne 1) { throw 'Leaf destructor anchor changed.' }
$source=[regex]::Replace($source,$oldPattern,'if (m_pLeafVertexBuffer) SAFE_RELEASE(m_pLeafVertexBuffer[i]);')
$frondCleanup=[regex]::Escape('if (m_pFrondIndexCounts[i] > 0)')+'\r?\n\s*SAFE_RELEASE\(m_pFrondIndexBuffers\[i\]\);'
if ([regex]::Matches($source,$frondCleanup).Count -ne 1) { throw 'Frond destructor anchor changed.' }
$source=[regex]::Replace($source,$frondCleanup,'if (m_pFrondIndexCounts && m_pFrondIndexBuffers && m_pFrondIndexCounts[i] > 0) SAFE_RELEASE(m_pFrondIndexBuffers[i]);')
# Branch/frond/leaf resource creation can fail. The destructor only releases
# initialized pointers. Treat device errors as a failed asset load.
$bufferReplacements=@(
    @{old='ms_lpd3dDevice->CreateVertexBuffer(m_unBranchVertexCount * sizeof(SFVFBranchVertex), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, D3DFVF_SPEEDTREE_BRANCH_VERTEX, D3DPOOL_DEFAULT, &m_pBranchVertexBuffer, nullptr);';new='if (FAILED(ms_lpd3dDevice->CreateVertexBuffer(m_unBranchVertexCount * sizeof(SFVFBranchVertex), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, D3DFVF_SPEEDTREE_BRANCH_VERTEX, D3DPOOL_DEFAULT, &m_pBranchVertexBuffer, nullptr))) throw std::runtime_error("Branch vertex buffer creation failed");'},
    @{old='m_pBranchVertexBuffer->Lock(0, 0, reinterpret_cast<void**>(&pVertexBuffer), 0);';new='if (FAILED(m_pBranchVertexBuffer->Lock(0, 0, reinterpret_cast<void**>(&pVertexBuffer), 0))) throw std::runtime_error("Branch vertex buffer lock failed");'},
    @{old='ms_lpd3dDevice->CreateVertexBuffer(m_unFrondVertexCount * sizeof(SFVFBranchVertex), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DFVF_SPEEDTREE_BRANCH_VERTEX, D3DPOOL_SYSTEMMEM, &m_pFrondVertexBuffer, nullptr);';new='if (FAILED(ms_lpd3dDevice->CreateVertexBuffer(m_unFrondVertexCount * sizeof(SFVFBranchVertex), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DFVF_SPEEDTREE_BRANCH_VERTEX, D3DPOOL_SYSTEMMEM, &m_pFrondVertexBuffer, nullptr))) throw std::runtime_error("Frond vertex buffer creation failed");'},
    @{old='m_pFrondVertexBuffer->Lock(0, 0, reinterpret_cast<void**>(&pVertexBuffer), D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK);';new='if (FAILED(m_pFrondVertexBuffer->Lock(0, 0, reinterpret_cast<void**>(&pVertexBuffer), D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK))) throw std::runtime_error("Frond vertex buffer lock failed");'},
    @{old='ms_lpd3dDevice->CreateIndexBuffer(m_pFrondIndexCounts[i] * sizeof(unsigned short), D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &m_pFrondIndexBuffers[i], nullptr);';new='if (FAILED(ms_lpd3dDevice->CreateIndexBuffer(m_pFrondIndexCounts[i] * sizeof(unsigned short), D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &m_pFrondIndexBuffers[i], nullptr))) throw std::runtime_error("Frond index buffer creation failed");'},
    @{old='m_pFrondIndexBuffers[i]->Lock(0, 0, reinterpret_cast<void**>(&pIndexBuffer), 0);';new='if (FAILED(m_pFrondIndexBuffers[i]->Lock(0, 0, reinterpret_cast<void**>(&pIndexBuffer), 0))) throw std::runtime_error("Frond index buffer lock failed");'},
    @{old='ms_lpd3dDevice->CreateVertexBuffer(usLeafCount * 6 * sizeof(SFVFLeafVertex), D3DUSAGE_DYNAMIC, D3DFVF_SPEEDTREE_LEAF_VERTEX, D3DPOOL_SYSTEMMEM, &m_pLeafVertexBuffer[unLod], nullptr);';new='if (FAILED(ms_lpd3dDevice->CreateVertexBuffer(usLeafCount * 6 * sizeof(SFVFLeafVertex), D3DUSAGE_DYNAMIC, D3DFVF_SPEEDTREE_LEAF_VERTEX, D3DPOOL_SYSTEMMEM, &m_pLeafVertexBuffer[unLod], nullptr))) throw std::runtime_error("Leaf vertex buffer creation failed");'},
    @{old='m_pLeafVertexBuffer[unLod]->Lock(0, 0, reinterpret_cast<void**>(&pVertexBuffer), D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK);';new='if (FAILED(m_pLeafVertexBuffer[unLod]->Lock(0, 0, reinterpret_cast<void**>(&pVertexBuffer), D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK))) throw std::runtime_error("Leaf vertex buffer lock failed");'}
)
foreach ($r in $bufferReplacements) { $source=Replace-Once $source $r.old $r.new }
$changes[$wrapper]=$source

$forest=Join-Path $client 'SpeedTreeLib\SpeedTreeForest.cpp'
$f=Read-Local $forest
if ($f.Contains('AMPHY_EDITOR_SPT_GUARD_V1') -or $f.Contains('Skipping incompatible SpeedTree')) {
    throw 'Previous Cinnamonfern deny-list is still active. Restore only that earlier guard before enabling this SDK.'
}
$f=Replace-Once $f 'CSpeedTreeWrapper* pTreeInst = pMainTree->MakeInstance();' ('CSpeedTreeWrapper* pTreeInst = pMainTree->MakeInstance();'+$nl+'    if (!pTreeInst) return nullptr;')
$changes[$forest]=$f
$area=Join-Path $client 'GameLib\Area.cpp'
$a=Read-Local $area
$old='dwType = prt::PROPERTY_TYPE_TREE;'
$new='dwType = pTree ? prt::PROPERTY_TYPE_TREE : prt::PROPERTY_TYPE_NONE;'
if (!$a.Contains($new)) { $changes[$area]=Replace-Once $a $old $new }

$main=Join-Path $we 'WorldEditor.cpp'
$w=Read-Local $main
if ([regex]::Matches($w,'#pragma\s+comment\s*\(\s*lib\s*,\s*"SpeedTreeRT\.lib"\s*\)').Count -ne 1) {
    throw 'WorldEditor SpeedTree link pragma changed.'
}
$changes[$main]=[regex]::Replace($w,'(#pragma\s+comment\s*\(\s*lib\s*,\s*)"SpeedTreeRT\.lib"(\s*\))','$1"SpeedTree41Amphy.lib"$2')

# All client libraries that include SpeedTreeWrapper.h must see the same adapter.
# Edit Debug|x64 only. Keep other configurations and original SDK untouched.
$projectChanges=@{}
$overlayInclude=Join-Path $overlay 'include'
$overlayLib=Join-Path $overlay 'lib'
$projects=@(Get-ChildItem -LiteralPath $client -Recurse -Filter '*.vcxproj' -File)
foreach ($p in $projects) {
    $doc=New-Object System.Xml.XmlDocument
    $doc.PreserveWhitespace=$true
    $doc.Load($p.FullName)
    $groups=@($doc.SelectNodes("/*[local-name()='Project']/*[local-name()='ItemDefinitionGroup']") |
        Where-Object { $_.GetAttribute('Condition') -match 'Debug\|x64' })
    if (!$groups.Count) { continue }
    foreach ($g in $groups) {
        $cl=$g.SelectSingleNode("*[local-name()='ClCompile']")
        if (!$cl) { continue }
        $inc=$cl.SelectSingleNode("*[local-name()='AdditionalIncludeDirectories']")
        if (!$inc) {
            $inc=$doc.CreateElement('AdditionalIncludeDirectories',$g.NamespaceURI)
            $inc.InnerText='%(AdditionalIncludeDirectories)'
            [void]$cl.AppendChild($inc)
        }
        $inc.InnerText=$overlayInclude+';'+$inc.InnerText
        if ($p.FullName -eq (Join-Path $we 'WorldEditor.vcxproj')) {
            $link=$g.SelectSingleNode("*[local-name()='Link']")
            if (!$link) { throw 'WorldEditor x64 Link settings missing.' }
            $dirs=$link.SelectSingleNode("*[local-name()='AdditionalLibraryDirectories']")
            if (!$dirs) { $dirs=$doc.CreateElement('AdditionalLibraryDirectories',$g.NamespaceURI); [void]$link.AppendChild($dirs); $dirs.InnerText='%(AdditionalLibraryDirectories)' }
            $dirs.InnerText=$overlayLib+';'+$dirs.InnerText
            $ignore=$link.SelectSingleNode("*[local-name()='IgnoreSpecificDefaultLibraries']")
            if (!$ignore) { $ignore=$doc.CreateElement('IgnoreSpecificDefaultLibraries',$g.NamespaceURI); [void]$link.AppendChild($ignore); $ignore.InnerText='%(IgnoreSpecificDefaultLibraries)' }
            $ignore.InnerText='SpeedTreeRT.lib;'+$ignore.InnerText
            $deps=$link.SelectSingleNode("*[local-name()='AdditionalDependencies']")
            if ($deps -and $deps.InnerText -match '(?i)(^|;)SpeedTreeRT\.lib(;|$)') {
                $deps.InnerText=($deps.InnerText -split ';' | Where-Object { $_ -notmatch '^(?i:SpeedTreeRT\.lib)$' }) -join ';'
            }
        }
    }
    $projectChanges[$p.FullName]=$doc
}
if (!$projectChanges.ContainsKey((Join-Path $we 'WorldEditor.vcxproj'))) { throw 'No Debug|x64 WorldEditor project.' }
New-Item -ItemType Directory -Path $overlayInclude,$overlayLib,(Join-Path $overlay 'backups') | Out-Null
$manifest=New-Object System.Collections.Generic.List[object]
try {
    Copy-Item -LiteralPath (Join-Path $include 'SpeedTreeRT.h'),(Join-Path $include 'SpeedTree41Native.h') -Destination $overlayInclude
    Copy-Item -LiteralPath $lib -Destination (Join-Path $overlayLib 'SpeedTree41Amphy.lib')
    $paths=@($changes.Keys)+@($projectChanges.Keys)
    $i=0
    foreach ($path in $paths) {
        $backup=Join-Path $overlay "backups\$i.bak"
        Copy-Item -LiteralPath $path -Destination $backup
        $manifest.Add([PSCustomObject]@{path=$path; backup=$backup; patchedSHA256=''})
        $i++
    }
    foreach ($path in $changes.Keys) { [IO.File]::WriteAllText($path,$changes[$path],$enc) }
    foreach ($path in $projectChanges.Keys) { $projectChanges[$path].Save($path) }
    foreach ($item in $manifest) { $item.patchedSHA256=(Get-FileHash -LiteralPath $item.path -Algorithm SHA256).Hash }
    @($manifest.ToArray()) | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $overlay 'restore.json') -Encoding UTF8
} catch {
    foreach ($item in $manifest) { Copy-Item -LiteralPath $item.backup -Destination $item.path -Force }
    throw
}
Write-Host "[OK] Local Debug|x64 overlay staged: $overlay" -ForegroundColor Green
Write-Host 'Rebuild the entire WorldEditor project closure; do not mix old objects or use this checkout for normal client Release.'
