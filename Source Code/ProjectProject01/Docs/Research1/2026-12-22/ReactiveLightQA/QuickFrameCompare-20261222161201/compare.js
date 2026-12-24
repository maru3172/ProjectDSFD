
const fs = require('node:fs'), path = require('node:path');
const { spawnSync } = require('node:child_process');
const root = process.cwd();
const out = process.argv[2];
const project = path.join(root, 'ProjectDFSD.uproject');
const version = JSON.parse(fs.readFileSync(project, 'utf8').replace(/^\uFEFF/, '')).EngineAssociation;
const editor = path.join('C:\\Program Files\\Epic Games', 'UE_' + version, 'Engine', 'Binaries', 'Win64', 'UnrealEditor-Cmd.exe');
const section = '/Script/ProjectProject01.ProjectProject01GameUserSettings';
function status(message) {
    fs.appendFileSync(path.join(out, 'status.log'), new Date().toISOString() + ' ' + message + '\n');
}
function idle() {
    const listing = spawnSync('C:\\Windows\\System32\\tasklist.exe', ['/FO', 'CSV', '/NH'], {encoding:'utf8', windowsHide:true, timeout:10000});
    if (listing.status !== 0) throw Error('Could not check editor/build activity');
    return !/^"(UnrealEditor[^"]*|UnrealBuildTool|LiveCodingConsole|UbaHost|cl|link)\.exe"/im.test(listing.stdout);
}
function files(dir) {
    if (!fs.existsSync(dir)) return [];
    return fs.readdirSync(dir,{withFileTypes:true}).flatMap(item => item.isDirectory() ? files(path.join(dir,item.name)) : [path.join(dir,item.name)]);
}
function summarize(csv) {
    const rows = fs.readFileSync(csv,'utf8').split(/\r?\n/).map(line=>line.split(',').map(v=>v.replace(/^["\uFEFF]+|"+$/g,'').trim()));
    const headers = rows.filter(row => row.includes('FrameTime') && row.includes('GPUTime'));
    if (!headers.length) throw Error('Engine FrameTime/GPUTime headers missing');
    const header = headers.at(-1);
    const fi = header.indexOf('FrameTime'), gi = header.indexOf('GPUTime');
    const values = rows.slice(rows.indexOf(headers[0])+1).filter(r=>Number(r[fi])>0 && Number.isFinite(Number(r[fi]))).slice(300);
    const frame = values.map(r=>Number(r[fi])), gpu = values.map(r=>Number(r[gi])).filter(v=>Number.isFinite(v)&&v>0);
    if (frame.length < 1400 || gpu.length < .95*frame.length) throw Error('Insufficient frame/GPU samples after stabilization');
    const pct = (s,p)=>s.sort((a,b)=>a-b)[Math.ceil(p*s.length)-1];
    return { samples:frame.length, gpuSamples:gpu.length, frame50:pct(frame,.5), frame95:pct(frame,.95), gpu50:pct(gpu,.5), gpu95:pct(gpu,.95), slow:frame.filter(v=>v>33.33).length };
}
function run(label, scale) {
    if (!idle()) throw Error('An editor/build process is active before ' + label);
    const dir = path.join(out,label);
    fs.mkdirSync(dir,{recursive:true});
    const log = path.join(dir,'Run.log');
    const exec = 'BugItGo -650 12600 160 0 0 0,GetIni GameUserSettings:'+section+' ScreenFlashScale,GetIni GameUserSettings:'+section+' VFXIntensity,r.VSync 0,t.MaxFPS 60,r.DynamicRes.OperationMode 0';
    const args = [project, '/Game/MyProject/Level/MannequinLightingTest', '-game','-unattended','-nop4','-nosplash','-RenderOffscreen','-windowed','-ResX=1280','-ResY=720','-NoVSync','-NoSound','-d3d12','-csvGpuStats','-csvCaptureFrames=1800','-ExitAfterCsvProfiling','-stdout','-FullStdOutLogOutput','-log','-UserDir='+dir,'-abslog='+log,'-ini:GameUserSettings:['+section+']:ScreenFlashScale='+scale+',['+section+']:VFXIntensity=Standard','-ExecCmds='+exec];
    const stdout = fs.openSync(path.join(dir,'stdout.log'),'w'), stderr = fs.openSync(path.join(dir,'stderr.log'),'w');
    status('Starting ' + label + ' ScreenFlashScale=' + scale);
    let result;
    try {
        result=spawnSync(editor,args,{cwd:root,windowsHide:true,timeout:240000,stdio:['ignore',stdout,stderr]});
    } finally {
        fs.closeSync(stdout);
        fs.closeSync(stderr);
    }
    if(result.status!==0) throw Error(label+' exited '+result.status+(result.error?' ('+result.error.message+')':''));
    const lines=fs.readFileSync(log,'utf8');
    if(!/LogCheatManager: BugItGo to: X=-650\.0+ Y=12600\.0+ Z=160\.0+/.test(lines)) throw Error(label+' camera position was not confirmed');
    const settings = [...lines.matchAll(/Final Value\(s\)[^\r\n]*(?:\r?\n[^\r\n]*){1,6}/g)].map(m=>m[0]);
    if (!settings.some(s=>new RegExp('ScreenFlashScale\\s*=\\s*'+scale+'(?:\\.0+)?(?:\\s|$)').test(s))) throw Error(label+' final flash setting missing in log');
    if (!settings.some(s=>/VFXIntensity\s*=\s*Standard(?:\s|$)/.test(s))) throw Error(label+' final VFX setting missing in log');
    const csv = files(path.join(dir,'Saved','Profiling','CSV')).filter(p=>p.endsWith('.csv'));
    if (csv.length!==1) throw Error(label+' expected one engine CSV');
    const report = {label,scale,csv:path.relative(root,csv[0]),log:path.relative(root,log),...summarize(csv[0])};
    fs.writeFileSync(path.join(dir,'summary.json'),JSON.stringify(report,null,2));
    status('Completed '+label+': '+JSON.stringify(report));
    return report;
}
try {
    const reduced = run('ReducedFlash',0);
    const standard = run('StandardFlash',1);
    fs.writeFileSync(path.join(out,'summary.json'),JSON.stringify({reduced,standard},null,2));
    status('Complete');
} catch(error) {
    status('Failed: '+error.message);
    process.exitCode=1;
}
