param(
    [string]$Owner = "rifataligamedev",
    [string]$Repository = "pascal-framewarp-lab"
)

$ErrorActionPreference = "Stop"
$origin = "https://github.com/$Owner/$Repository.git"
Set-Location (Resolve-Path (Join-Path $PSScriptRoot ".."))

# A source ZIP has no .git directory; initialize it on first publish.
if (-not (Test-Path ".git")) {
    git init
    if ($LASTEXITCODE -ne 0) { throw "git init failed." }
    git branch -M main
    git add .
    git commit -m "Initial D3D12 Shader Model 5.0 reprojection prototype"
    if ($LASTEXITCODE -ne 0) { throw "Initial commit failed." }
}

$existing = git remote get-url origin 2>$null
if ($LASTEXITCODE -eq 0 -and $existing) {
    git remote set-url origin $origin
} else {
    git remote add origin $origin
}
if ($LASTEXITCODE -ne 0) { throw "Could not configure the origin remote." }

# The GitHub repository must already exist and be empty.
git push --set-upstream origin main
if ($LASTEXITCODE -ne 0) { throw "Push failed. Check GitHub authentication and confirm the remote repository is empty." }
