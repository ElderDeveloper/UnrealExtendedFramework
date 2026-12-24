# Measure the original packaged -NativeTake and -DirectTake outputs without changing either capture.
param([Parameter(Mandatory)][string]$Takes, [switch]$Raster)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
if (-not ('EAnimTakeMetrics' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;

public static class EAnimTakeMetrics
{
    static bool Foreground(byte[] p, int i, bool mask)
    {
        if (mask) return p[i] != 0;
        // Bright fixture against a black background. Alpha is ignored.
        int j = 4 * i;
        return Math.Max(p[j], Math.Max(p[j+1], p[j+2])) >= 64;
    }

    static List<int> Edges(byte[] p, int w, int h, bool mask = false)
    {
        var edges = new List<int>();
        // Retain the original brightness comparison above the floor. Raster
        // takes have no floor and use the full visible GBuffer foreground.
        int bottom = mask ? h-1 : (int)(h * 0.55);
        for (int y = 1; y < bottom; ++y)
        for (int x = 1; x < w-1; ++x)
        {
            int i = y*w+x;
            if (Foreground(p,i,mask) && (!Foreground(p,i-1,mask) || !Foreground(p,i+1,mask)
                || !Foreground(p,i-w,mask) || !Foreground(p,i+w,mask))) edges.Add(i);
        }
        if (edges.Count == 0) throw new Exception("No foreground edges in capture");
        return edges;
    }

    static void Directed(List<int> a, List<int> b, int w, List<double> distances)
    {
        foreach (int i in a)
        {
            int x = i%w, y = i/w, best = int.MaxValue;
            foreach (int k in b)
            {
                int dy = k/w-y;
                if (dy>0 && dy*dy >= best) break;
                int dx = k%w-x;
                best = Math.Min(best,dx*dx+dy*dy);
                if (best == 0) break;
            }
            distances.Add(Math.Sqrt(best));
        }
    }

    static List<double> Distances(List<int> native, List<int> direct, int w)
    {
        var distances = new List<double>();
        Directed(native,direct,w,distances);
        Directed(direct,native,w,distances);
        distances.Sort();
        return distances;
    }

    // Little-endian words from FTrialRaster. Keep covered pixels with no
    // velocity written so a missing pass cannot look like two equal images.
    class Capture
    {
        public readonly byte[] Mask;
        public readonly uint[] Velocity;
        public readonly int Count;
        public int Clear;
        public Capture(byte[] bytes, int frame, int w, int h)
        {
            if (bytes.Length<24 || bytes.Length%8!=0 || BitConverter.ToUInt32(bytes,0)!=0x31415245u
                || BitConverter.ToInt32(bytes,4)!=w || BitConverter.ToInt32(bytes,8)!=h
                || BitConverter.ToInt32(bytes,12)!=frame) throw new Exception("Invalid raster header");
            Mask = new byte[w*h];
            Velocity = new uint[w*h];
            Count = (bytes.Length-16)/8;
            int last = -1;
            for (int j=16; j<bytes.Length; j+=8)
            {
                int i = BitConverter.ToInt32(bytes,j);
                if (i<=last || i>=w*h || i%w==0 || i%w==w-1 || i<w || i>=w*(h-1))
                    throw new Exception("Invalid, duplicate or clipped foreground pixel "+i+" at frame "+frame);
                last = i;
                Mask[i]=1;
                Velocity[i]=BitConverter.ToUInt32(bytes,j+4);
                if (Velocity[i]==0) Clear++;
            }
        }
    }

    // UE 5.6 Common.ush DecodeVelocityFromTexture, SM6 gamma encoding.
    // Clip displacement spans two NDC units across the full target.
    static double Displacement(uint q, int dimension)
    {
        double v = ((q & 65535)-32767.0)/(65535.0*.499*.5);
        return .25 * dimension * v * Math.Abs(v);
    }

    public static double[] CompareRaster(byte[] a, byte[] b, int frame, int w, int h)
    {
        var first = new Capture(a,frame,w,h);
        var second = new Capture(b,frame,w,h);
        var edges = Distances(Edges(first.Mask,w,h,true),Edges(second.Mask,w,h,true),w);
        var errors = new List<double>();
        int worst=-1, moving=0;
        double max=0, firstPeak=0, secondPeak=0;
        for (int i=0; i<w*h; ++i)
        {
            if (first.Mask[i]==0 || second.Mask[i]==0) continue;
            uint va = first.Velocity[i], vb = second.Velocity[i];
            double ax = va==0 ? 0 : Displacement(va,w), ay = va==0 ? 0 : -Displacement(va>>16,h);
            double bx = vb==0 ? 0 : Displacement(vb,w), by = vb==0 ? 0 : -Displacement(vb>>16,h);
            double d = Math.Sqrt((ax-bx)*(ax-bx)+(ay-by)*(ay-by));
            firstPeak = Math.Max(firstPeak,Math.Sqrt(ax*ax+ay*ay));
            secondPeak = Math.Max(secondPeak,Math.Sqrt(bx*bx+by*by));
            if (Math.Abs(ax)+Math.Abs(ay)>.01) moving++;
            if (d>max) {max=d; worst=i;}
            errors.Add(d);
        }
        if (errors.Count==0) throw new Exception("No common pixels in capture");
        errors.Sort();
        return new double[]{first.Count,second.Count,errors.Count,first.Clear,second.Clear,
            edges.Count,edges[(int)Math.Ceiling(.95*edges.Count)-1],edges[edges.Count-1],
            edges.FindAll(v=>v>1).Count,moving,firstPeak,secondPeak,
            errors[(int)Math.Ceiling(.95*errors.Count)-1],max,errors.FindAll(v=>v>1).Count,worst};
    }

    public static double[] Compare(byte[] a,byte[] b,int w,int h)
    {
        int changed = 0, above = 0, peak = 0;
        double sum = 0, square = 0;
        for (int i=0; i<a.Length; i+=4)
        {
            int max = 0;
            for (int c=0; c<3; ++c)
            {
                int d = Math.Abs(a[i+c] - b[i+c]);
                sum += d; square += d*d;
                max = Math.Max(max,d);
            }
            if (max>0) changed++;
            if (max>8) above++;
            peak = Math.Max(peak,max);
        }
        var native = Edges(a,w,h);
        var direct = Edges(b,w,h);
        var distances = Distances(native,direct,w);
        int n = distances.Count;
        return new double[]{changed,above,peak,sum/(w*h*3),Math.Sqrt(square/(w*h*3)),
            native.Count,direct.Count,distances[(int)Math.Ceiling(.95*n)-1],distances[n-1],
            distances.FindAll(v => v > 1.0).Count};
    }
}
'@
}

function Read-AnimationCapture([string]$Path) {
    $bitmap = [System.Drawing.Bitmap]::new($Path)
    try {
        if ($bitmap.Width -ne 1920 -or $bitmap.Height -ne 1080) { throw "Expected a 1920x1080 capture at $Path" }
        $rect = [System.Drawing.Rectangle]::new(0,0,$bitmap.Width,$bitmap.Height)
        $data = $bitmap.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            if ($data.Stride -ne 7680) { throw "Unexpected row stride at $Path" }
            $bytes = [byte[]]::new($data.Stride*$data.Height)
            [Runtime.InteropServices.Marshal]::Copy($data.Scan0,$bytes,0,$bytes.Length)
            return ,$bytes
        } finally { $bitmap.UnlockBits($data) }
    } finally { $bitmap.Dispose() }
}

$native = @(Import-Csv -LiteralPath "$Takes/Native.csv")
$direct = @(Import-Csv -LiteralPath "$Takes/Direct.csv")
if ($native.Count -ne 1680 -or $direct.Count -ne 1680) { throw 'Expected 240 frames with 7 joints in each trace.' }
$fields = 'frame','clip','seconds','command','expectedMarker','eyeX','eyeY','eyeZ','pitch','yaw','fov','worldY','joint'
$poseFields = 'x','y','z','qx','qy','qz','qw','sx','sy','sz'
$summary = for ($frame = 0; $frame -lt 240; $frame++) {
    $position = $angle = $scale = 0.0
    $positionJoint = $angleJoint = $scaleJoint = ''
    $mismatches = 0
    $seen = @{}
    for ($j = 0; $j -lt 7; $j++) {
        $a = $native[7*$frame+$j]
        $b = $direct[7*$frame+$j]
        if ([int]$a.frame -ne $frame -or !$a.joint -or $seen.ContainsKey($a.joint)) { throw "Invalid joint order in frame $frame" }
        $seen[$a.joint] = 1
        foreach ($key in $fields) { if ($a.$key -cne $b.$key) { $mismatches++ } }
        foreach ($key in $poseFields) {
            if ([string]::IsNullOrEmpty($a.$key) -or [string]::IsNullOrEmpty($b.$key) -or
                !([math]::Abs([double]$a.$key) -lt [double]::PositiveInfinity) -or
                !([math]::Abs([double]$b.$key) -lt [double]::PositiveInfinity)) { throw "Invalid $key at frame $frame" }
        }
        $dx = [double]$a.x - [double]$b.x
        $dy = [double]$a.y - [double]$b.y
        $dz = [double]$a.z - [double]$b.z
        $cm = [math]::Sqrt($dx*$dx+$dy*$dy+$dz*$dz)
        $dot = $na = $nb = 0.0
        foreach ($key in 'qx','qy','qz','qw') {
            $left = [double]$a.$key
            $right = [double]$b.$key
            $dot += $left*$right
            $na += $left*$left
            $nb += $right*$right
        }
        if ($na -lt 1e-10 -or $nb -lt 1e-10) { throw "Invalid quaternion at frame $frame" }
        $degrees = 360.0/[math]::PI * [math]::Acos([math]::Min(1.0,[math]::Abs($dot)/[math]::Sqrt($na*$nb)))
        if ($cm -gt $position) { $position = $cm; $positionJoint = $a.joint }
        if ($degrees -gt $angle) { $angle = $degrees; $angleJoint = $a.joint }
        foreach ($key in 'sx','sy','sz') {
            $delta = [math]::Abs([double]$a.$key - [double]$b.$key)
            if ($delta -gt $scale) { $scale = $delta; $scaleJoint = $a.joint }
        }
    }
    [pscustomobject]@{
        frame=$frame; clip=$a.clip; seconds=$a.seconds; command=$a.command; expectedMarker=$a.expectedMarker
        inputFieldMismatches=$mismatches; maxPositionCm=$position; positionJoint=$positionJoint
        maxAngleDeg=$angle; angleJoint=$angleJoint; scaleMaxAbs=$scale; scaleJoint=$scaleJoint
    }
}
function Write-AnimationMeasurement([string]$Name, [object[]]$Rows) {
    $options = @{}
    if ($PSVersionTable.PSVersion.Major -lt 6) { $options.NoTypeInformation = $true }
    $Rows | ForEach-Object {
        $output = [ordered]@{}
        foreach ($item in $_.PSObject.Properties) {
            $output[$item.Name] = if ($item.Value -is [double]) {
                $item.Value.ToString('R',[Globalization.CultureInfo]::InvariantCulture)
            } else { $item.Value }
        }
        [pscustomobject]$output
    } | Export-Csv @options -LiteralPath (Join-Path $Takes $Name)
}
if ($Raster) {
    Write-AnimationMeasurement 'RasterTrace.csv' $summary
    if ($summary | Where-Object { $_.inputFieldMismatches -or $_.maxPositionCm -gt 0.5 -or $_.maxAngleDeg -gt 1 }) {
        throw 'Raster poses or camera commands differ beyond the target limits.'
    }
    $rows = foreach ($frame in 27,87,121,176,177,180,181) {
        $id = '{0:000}' -f $frame
        $a = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath "$Takes/Native-$id.raster").Path)
        $b = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath "$Takes/Direct-$id.raster").Path)
        $m = [EAnimTakeMetrics]::CompareRaster($a,$b,$frame,1920,1080)
        [pscustomobject]@{
            frame=$frame; width=1920; height=1080; nativePixels=$m[0]; directPixels=$m[1]; commonPixels=$m[2]
            nativeClear=$m[3]; directClear=$m[4]; edgeSamples=$m[5]; p95EdgePx=$m[6]; maxEdgePx=$m[7]; edgesOver1Px=$m[8]
            moving=$m[9]; nativePeakPx=$m[10]; directPeakPx=$m[11]; p95VelocityErrorPx=$m[12]; maxVelocityErrorPx=$m[13]
            velocitiesOver1Px=$m[14]; worstLinearPixel=$m[15]
            pass=(!$m[8] -and !$m[14] -and $(if ($frame -in 177,180) {
                $m[10] -le 1 -and $m[11] -le 1
            } else {
                $m[9] -gt 0 -and $m[11] -gt .01 -and !$m[3] -and !$m[4]
            }))
        }
    }
    Write-AnimationMeasurement 'RasterComparison.csv' $rows
    $rows
    if ($rows | Where-Object { !$_.pass }) { throw 'Raster test failed. See RasterComparison.csv.' }
    return
}
$images = foreach ($frame in 27,87,121,177,181) {
    $id = '{0:000}' -f $frame
    $a = Read-AnimationCapture "$Takes/Native-$id.png"
    $b = Read-AnimationCapture "$Takes/Direct-$id.png"
    $m = [EAnimTakeMetrics]::Compare($a,$b,1920,1080)
    [pscustomobject]@{
        frame=$frame; width=1920; height=1080; changedPixels=$m[0]; pixelsOver8=$m[1]
        maxChannelError=$m[2]; meanAbsRgb=$m[3]; rmsRgb=$m[4]
        edgeMaxChannelThreshold=64; edgeYExclusive=594; nativeEdgePixels=$m[5]; directEdgePixels=$m[6]
        p95EdgePx=$m[7]; maxEdgePx=$m[8]; edgeSamplesOver1Px=$m[9]
    }
}
$report = [pscustomobject]@{
    frames=$summary.Count; jointSamples=$native.Count; imagePairs=$images.Count
    commandAndMetadataMismatches=($summary | Measure-Object inputFieldMismatches -Sum).Sum
    maxPositionCm=($summary | Measure-Object maxPositionCm -Maximum).Maximum
    maxAngleDeg=($summary | Measure-Object maxAngleDeg -Maximum).Maximum
    scaleMaxAbs=($summary | Measure-Object scaleMaxAbs -Maximum).Maximum
    maxEdgePx=($images | Measure-Object maxEdgePx -Maximum).Maximum
    maxMeanAbsRgb=($images | Measure-Object meanAbsRgb -Maximum).Maximum
}
Write-AnimationMeasurement 'TraceComparison.csv' $summary
Write-AnimationMeasurement 'PixelComparison.csv' $images
Write-AnimationMeasurement 'TakeComparison.csv' @($report)
$report
if ($report.commandAndMetadataMismatches -or $report.maxPositionCm -gt 0.5 -or
    $report.maxAngleDeg -gt 1 -or $report.maxEdgePx -gt 1) {
    throw 'Lit take comparison failed. See TraceComparison.csv and PixelComparison.csv.'
}
