$commits = git log --oneline 7e14653..HEAD --reverse
$commitHashes = @()
foreach ($line in $commits) {
    $hash = $line.Substring(0, 7)
    $commitHashes += $hash
}

# For each commit, amend the message to remove Codebuff lines
foreach ($hash in $commitHashes) {
    $msg = git log -1 --format=%B $hash
    $cleanMsg = $msg -replace "(?m)^Generated with Codebuff.*$", "" -replace "(?m)^Co-Authored-By: Codebuff.*$", ""
    $cleanMsg = $cleanMsg.Trim()
    
    if ($msg -ne $cleanMsg) {
        Write-Host "Fixing commit $hash"
        git commit --amend -m "$cleanMsg" --no-edit
    }
}