param([Parameter(Mandatory=$true)][string]$Folder)
$ErrorActionPreference = 'Stop'
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::InvariantCulture
function Orders([string[]]$Stops, [string[]]$Prefix) {
    if ($Stops.Count -eq 0) { return ,$Prefix }
    foreach ($item in $Stops) {
        $left = @($Stops | Where-Object { $_ -ne $item })
        Orders $left ($Prefix + $item)
    }
}
$plans = Import-Csv "$Folder/plans.csv" | Where-Object policy -eq free
$matrices = Import-Csv "$Folder/matrices.csv"
$checks = foreach ($plan in $plans) {
    $nodes = $plan.route -split ' > '
    $possible = @(Orders $nodes[1..($nodes.Count-2)] @($nodes[0]))
    $rows = $matrices | Where-Object {
        $_.tour -eq $plan.tour -and $_.templates -eq $plan.templates -and $_.level -eq $plan.level
    }
    foreach ($g in ($rows | Group-Object seed,policy)) {
        $costs = @{}
        foreach ($leg in $g.Group) { $costs[$leg.from + '|' + $leg.to] = [double]$leg.estimated_s }
        $best = [double]::PositiveInfinity
        $original = [double]::PositiveInfinity
        foreach ($stops in $possible) {
            $route = $stops + $nodes[-1]
            $total = 0.0
            for ($i=1; $i -lt $route.Count; $i++) {
                $total += $costs[$route[$i-1] + '|' + $route[$i]]
            }
            if (($route -join ' > ') -eq $plan.route) { $original = $total }
            if ($total -lt $best) { $best = $total }
        }
        [pscustomobject]@{
            tour=$plan.tour;level=$plan.level;templates=$plan.templates;seed=$g.Group[0].seed
            policy=$g.Group[0].policy;free_order_s=$original;best_s=$best
            changed=[int]($original -gt $best + 0.000001)
        }
    }
}
$checks | Export-Csv "$Folder/scenario_choices.csv" -NoTypeInformation -Encoding utf8
$checks | Group-Object policy,templates | ForEach-Object {
    [pscustomobject]@{group=$_.Name;cases=$_.Count;changes=($_.Group | Measure-Object changed -Sum).Sum}
}
