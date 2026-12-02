$content = Get-Content "D:\UnrealProject\Carnifall\Plugins\fluxPrime\Source\fluxPrimeEditor\Private\Workbench\FluxPrimeWorkbench.cpp" -Raw

# Find the marker
$marker = "    // ========================================================================`n    // Dock Space Widget (Recursive Splitter Tree Builder)`n    // ========================================================================"
$idx = $content.IndexOf($marker)

if ($idx -ge 0) {
    $afterMarker = $idx + $marker.Length
    
    # Find the actual SFluxPrimeDockSpace class (the second occurrence)
    $classPattern = "class SFluxPrimeDockSpace : public SCompoundWidget"
    $firstClassIdx = $content.IndexOf($classPattern)
    $secondClassIdx = $content.IndexOf($classPattern, $firstClassIdx + 1)
    
    if ($secondClassIdx -gt $afterMarker) {
        # Remove everything between afterMarker and secondClassIdx, insert the class
        $newContent = $content.Substring(0, $afterMarker) + "`n`n    class SFluxPrimeDockSpace : public SCompoundWidget" + $content.Substring($secondClassIdx + $classPattern.Length)
        [IO.File]::WriteAllText('D:\UnrealProject\Carnifall\Plugins\fluxPrime\Source\fluxPrimeEditor\Private\Workbench\FluxPrimeWorkbench.cpp', $newContent)
        Write-Host "Fixed! New length: $($newContent.Length)"
    } else {
        Write-Host "Second class not found after marker"
    }
} else {
    Write-Host "Marker not found"
}