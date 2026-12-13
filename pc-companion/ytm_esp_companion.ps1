# Wrapper de compatibilidade -> redireciona para o novo DeskHub Companion v2.5
$target = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "deskhub_companion.ps1"
& $target
