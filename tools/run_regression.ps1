# Run from a configured build. Outputs stay under build/, separate from the published data.
param([switch]$SkipGraphics)

$ErrorActionPreference = 'Stop'

function Invoke-D5Xmake {
    & xmake.exe @args
    if ($LASTEXITCODE -ne 0) { throw "Xmake failed: $args" }
}

Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $results = Join-Path $PWD.Path 'build/regression'
    New-Item -ItemType Directory -Force -Path $results | Out-Null

    Invoke-D5Xmake build -P . -y -j 3
    Invoke-D5Xmake test -P .
    if (-not $SkipGraphics) {
        Invoke-D5Xmake run -P . pd_gl_check
        Invoke-D5Xmake run -P . pd_viewer --smoke "$results/viewer"
    }

    Invoke-D5Xmake run -P . pd_tests --csv "$results/phase3.csv"
    Invoke-D5Xmake run -P . pd_experiments "$results/phase4"
    Invoke-D5Xmake run -P . pd_contact_tests --csv "$results/loads.csv"
    Invoke-D5Xmake run -P . pd_model_tests --csv "$results/trials.csv"
    Invoke-D5Xmake run -P . pd_impact "$results/beam-impact.csv"

    & python.exe tools/check_regression.py $results
    if ($LASTEXITCODE -ne 0) { throw 'Numerical regression failed' }
    Write-Output "PASS  Results saved in $results"
} finally {
    Pop-Location
}
