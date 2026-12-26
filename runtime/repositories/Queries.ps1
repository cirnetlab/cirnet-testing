function Read-Repository([string]$Path) {
    $binding = Get-ContinuityRepository (Read-LocalPath $Path)
    $head = Get-ContinuityHead $binding
    $origin = @(Get-ContinuityLocalOrigin $binding | ForEach-Object {
        if ($_ -cmatch '^(?:https://github\.com/|git@github\.com:)[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+\z') { $_ }
    })
    @{ path=$binding.root; head=$head; origin=$origin }
}
