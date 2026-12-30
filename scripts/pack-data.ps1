# Compresses plain-text data/*.txt catalogs into build/gen/data/*.txt using Windows ntdll
# XPRESS_HUFF ("G6RZ" + uint32 raw_size + compressed payload; read by src/core/packed_resource.h).
# Shrinks embedded .rsrc in gta6director.dll and gta6-ui-lab.exe by ~3 MB each with zero new DLL imports.

param(
  [Parameter(Mandatory)][string]$SourceDir,
  [Parameter(Mandatory)][string]$OutDir
)

$ErrorActionPreference = 'Stop'

if (-not ('Gta6NtdllPack' -as [type])) {
  Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class Gta6NtdllPack {
  private const ushort COMPRESSION_FORMAT_XPRESS_HUFF = 4;
  private const ushort COMPRESSION_ENGINE_MAXIMUM = 0x0100;

  [DllImport("ntdll.dll")]
  private static extern int RtlGetCompressionWorkSpaceSize(ushort formatAndEngine, out uint compWs, out uint fragWs);

  [DllImport("ntdll.dll")]
  private static extern int RtlCompressBuffer(
      ushort formatAndEngine, byte[] src, uint srcSize, byte[] dst, uint dstSize,
      uint chunkSize, out uint finalSize, byte[] workSpace);

  public static byte[] Compress(byte[] raw) {
    if (raw == null || raw.Length == 0) return raw;
    ushort fmt = (ushort)(COMPRESSION_FORMAT_XPRESS_HUFF | COMPRESSION_ENGINE_MAXIMUM);
    uint compWs, fragWs;
    int st = RtlGetCompressionWorkSpaceSize(fmt, out compWs, out fragWs);
    if (st != 0) {
      fmt = COMPRESSION_FORMAT_XPRESS_HUFF;
      st = RtlGetCompressionWorkSpaceSize(fmt, out compWs, out fragWs);
      if (st != 0) return raw;
    }
    byte[] ws = new byte[compWs];
    byte[] dst = new byte[raw.Length + 64];
    uint outSize = 0;
    st = RtlCompressBuffer(fmt, raw, (uint)raw.Length, dst, (uint)dst.Length, 4096, out outSize, ws);
    if (st != 0 || outSize + 8 >= (uint)raw.Length) return raw;
    byte[] result = new byte[8 + outSize];
    result[0] = (byte)'G'; result[1] = (byte)'6'; result[2] = (byte)'R'; result[3] = (byte)'Z';
    uint rawLen = (uint)raw.Length;
    result[4] = (byte)(rawLen & 0xFF);
    result[5] = (byte)((rawLen >> 8) & 0xFF);
    result[6] = (byte)((rawLen >> 16) & 0xFF);
    result[7] = (byte)((rawLen >> 24) & 0xFF);
    Buffer.BlockCopy(dst, 0, result, 8, (int)outSize);
    return result;
  }
}
'@
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$rawTotal = 0L
$packedTotal = 0L
foreach ($file in Get-ChildItem -LiteralPath $SourceDir -Filter *.txt -File | Sort-Object Name) {
  $dst = Join-Path $OutDir $file.Name
  $raw = [IO.File]::ReadAllBytes($file.FullName)
  $rawTotal += $raw.Length
  if ([IO.File]::Exists($dst) -and [IO.File]::GetLastWriteTimeUtc($dst) -ge $file.LastWriteTimeUtc) {
    $packedTotal += (Get-Item -LiteralPath $dst).Length
    continue
  }
  $packed = [Gta6NtdllPack]::Compress($raw)
  $packedTotal += $packed.Length
  $tmp = "$dst.new"
  [IO.File]::WriteAllBytes($tmp, $packed)
  Move-Item -LiteralPath $tmp -Destination $dst -Force
}
Write-Host ("Packed data catalogs: {0:N2} MB -> {1:N2} MB" -f ($rawTotal / 1MB), ($packedTotal / 1MB))
