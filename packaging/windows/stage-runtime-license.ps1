param([Parameter(Mandatory = $true)][string]$Output)
$ErrorActionPreference = 'Stop'
$url = 'https://visualstudio.microsoft.com/wp-content/uploads/2025/10/Visual-C-V14-License-Redistributable_and_Runtime_ENU.docx'
$file = Join-Path $env:RUNNER_TEMP 'vc-runtime-license.docx'
Invoke-WebRequest $url -OutFile $file
$document = [IO.Compression.ZipFile]::OpenRead($file)
try {
    $reader = [IO.StreamReader]::new($document.GetEntry('word/document.xml').Open())
    try { [xml]$xml = $reader.ReadToEnd() }
    finally { $reader.Dispose() }
    $namespaces = [Xml.XmlNamespaceManager]::new($xml.NameTable)
    $namespaces.AddNamespace('w', $xml.DocumentElement.GetNamespaceOfPrefix('w'))
    $paragraphs = foreach ($paragraph in $xml.SelectNodes('//w:p', $namespaces)) {
        ($paragraph.SelectNodes('.//w:t', $namespaces) | ForEach-Object { $_.InnerText }) -join ''
    }
    if (-not ($paragraphs -match 'LICENSE TERMS')) { throw 'Microsoft runtime license text is missing.' }
    @($url, '') + $paragraphs | Set-Content -LiteralPath $Output -Encoding utf8
} finally {
    $document.Dispose()
}
