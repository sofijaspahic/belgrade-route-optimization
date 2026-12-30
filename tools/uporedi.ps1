param([Parameter(Mandatory=$true)][string]$Folder)
$ErrorActionPreference = 'Stop'
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::InvariantCulture
$rows = Import-Csv "$Folder/outcomes.csv"
$primary = @($rows | Where-Object { $_.policy -eq 'background' -and $_.templates -eq '24' })
$summary = foreach ($g in ($primary | Group-Object tour,level)) {
    $r = $g.Group
    $complete = ($r | Measure-Object completed -Sum).Sum
    $total = ($r | Measure-Object configured -Sum).Sum
    [pscustomobject]@{
        tour = $r[0].tour
        level = $r[0].level
        scenarios = $r.Count
        completed = $complete
        incomplete = $total - $complete
        mean_travel_s = ($r | Measure-Object mean_travel_s -Average).Average
        mean_wait_s = ($r | Measure-Object mean_wait_s -Average).Average
        late_fraction = ($r | Measure-Object late -Sum).Sum / $complete
    }
}
$summary | Export-Csv "$Folder/demand_summary.csv" -NoTypeInformation -Encoding utf8
$pairs = foreach ($g in ($primary | Group-Object tour,seed)) {
    $low = $g.Group | Where-Object level -eq 'low'
    $high = $g.Group | Where-Object level -eq 'high'
    if ($low.completed -ne $low.configured -or $high.completed -ne $high.configured) { continue }
    [pscustomobject]@{
        tour = $low.tour
        seed = $low.seed
        travel_s = [double]$high.mean_travel_s - [double]$low.mean_travel_s
        wait_s = [double]$high.mean_wait_s - [double]$low.mean_wait_s
        late_fraction = [double]$high.late_fraction - [double]$low.late_fraction
    }
}
$pairs | Export-Csv "$Folder/demand_pairs.csv" -NoTypeInformation -Encoding utf8
$statistics = foreach ($g in ($pairs | Group-Object tour)) {
    foreach ($metric in 'travel_s','wait_s','late_fraction') {
        $mean = ($g.Group | Measure-Object $metric -Average).Average
        $squared = 0.0
        foreach ($pair in $g.Group) { $squared += [Math]::Pow($pair.$metric - $mean, 2) }
        if ($g.Count -lt 2) { continue }
        $margin = 1.96 * [Math]::Sqrt($squared / ($g.Count - 1) / $g.Count)
        [pscustomobject]@{tour=$g.Name;metric=$metric;pairs=$g.Count;mean_difference=$mean;
            ci95_low=$mean-$margin;ci95_high=$mean+$margin}
    }
}
$statistics | Export-Csv "$Folder/demand_differences.csv" -NoTypeInformation -Encoding utf8
$population = Import-Csv "$Folder/population.csv" | Where-Object { $_.tour -eq 'long' -and $_.templates -eq '24' }
$counts = foreach ($g in ($population | Group-Object level,mode)) {
    $r = $g.Group
    [pscustomobject]@{
        level=$r[0].level; mode=$r[0].mode; expected=$r[0].expected_arrivals; cap=$r[0].cap
        generated=($r | Measure-Object generated -Average).Average
        capped_scenarios=($r | Measure-Object cap_reached -Sum).Sum
        scenarios=$g.Count
    }
}
$counts | Export-Csv "$Folder/cap_summary.csv" -NoTypeInformation -Encoding utf8
$summary | Format-Table -AutoSize
