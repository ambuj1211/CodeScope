$Global:Banner = "hello"

function Get-Greeting {
    param([string]$Name)
    Write-Output $Name
}

Import-Module .\powershell_helper
Import-Module "$PSScriptRoot\Dynamic.psm1"
Import-Module ..\outside.psm1
