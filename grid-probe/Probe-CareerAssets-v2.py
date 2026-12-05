"""Read-only GRID Legends career asset probe, v0.2.
ERP format reference: https://github.com/EgoEngineModding/Ego-Engine-Modding
ErpFile, ErpResource, ErpFragment, ErpCompressionAlgorithm.
Independent bounded reader; never modifies game files or saves.
"""
import argparse,csv,pathlib,re,struct,zlib,zipfile,json,time
try:
    import zstandard as zstd
except ImportError:
    zstd=None
MAX=16*1024*1024
KEY=re.compile(r'career|roster|entrant|driver|teammate|team_mate|database|gamedb|locali[sz]|language|mckane|manzi|ravenwest',re.I)
SKIP=re.compile(r'[/\\](?:textures?|mipmaps?|replays?|animations?|audio|sounds?|shaders?|particles?|meshes|livery|team_livery|sponsors?)[/\\]|\.tif(?:\.|$)',re.I)
NAME=re.compile(r'(?<![a-z])(?:mckane|manzi)(?![a-z])',re.I)
ASSIGN=re.compile(r'(?<![a-z])(?:teammate|team_mate|driver_id|driverid|driver_profile|driverprofile|entrant_id|roster)(?![a-z])',re.I)
DATA={'.xml','.bxml','.json','.csv','.txt','.cfg','.ini','.lua','.db','.sqlite','.bin','.dat','.lng','.loc','.assetgroup','.jpk','.pck','.pkg','.yaml','.yml'}
def read(f,n):
    if not 0<=n<=MAX: raise ValueError('invalid length')
    b=f.read(n)
    if len(b)!=n: raise EOFError('truncated')
    return b
def u(f,fmt):return struct.unpack('<'+fmt,read(f,struct.calcsize('<'+fmt)))
def string(b):return b.split(b'\0',1)[0].decode('utf-8','replace')
def index(f,size):
    magic,v=u(f,'II')
    if magic!=1263555141 or v>4:raise ValueError('unsupported ERP magic/version')
    read(f,24);base,=u(f,'Q');read(f,8);count,_=u(f,'ii')
    if not 56<=base<=size or not 0<=count<=100000:raise ValueError('invalid ERP directory')
    for _ in range(count):
        _,n=u(f,'Ih')
        if not 1<=n<=16384:raise ValueError('bad name length')
        name=string(read(f,n));kind=string(read(f,16));read(f,4)
        if v>=4:read(f,2)
        num,=u(f,'B');frags=[]
        for j in range(num):
            tag=string(read(f,4));off,raw,_=u(f,'QQi')
            alg,packed=u(f,'BQ') if v>2 else (0,raw)
            if off>size-base or packed>size-base-off:raise ValueError('fragment outside archive')
            frags.append((j,tag,base+off,raw,packed,alg))
        if v>2:read(f,16)
        if f.tell()>base:raise ValueError('directory overrun')
        yield name,kind,frags
def decode(b,n,alg):
    if n>MAX:raise ValueError('fragment too large')
    if alg in (0,129,144,145):out=b
    elif alg==1:
        d=zlib.decompressobj();out=d.decompress(b,n+1)
        if not d.eof:raise ValueError('invalid zlib stream')
    elif alg in (3,16,17):
        if zstd is None:raise RuntimeError('install zstandard')
        out=zstd.ZstdDecompressor(max_window_size=65536).decompress(b,max_output_size=max(n,1))
    else:raise ValueError('unsupported compression '+hex(alg))
    if len(out)!=n:raise ValueError('size mismatch')
    return out
def rank(s):
    if SKIP.search(s):return 3
    if KEY.search(s):return 0
    if re.search(r'^(?:game|ui_package|frontend|database|localisation|localization|language)(?:/|$)',s,re.I):return 1
    return 2
def main(root,budget):
    out=pathlib.Path.cwd()/('GRIDCareerV2_'+time.strftime('%Y%m%d_%H%M%S'))
    out.mkdir()
    stats=dict(archives=0,archive_errors=0,resources=0,fragments=0,expanded_bytes=0,loose_bytes=0,name_hits=0,assignment_hits=0,skipped_budget=0,missing_zstd=0)
    files=[]
    for p in root.rglob('*'):
        if p.is_file():
            try:files.append((p,p.relative_to(root).as_posix(),p.stat().st_size))
            except OSError:pass
    files.sort(key=lambda x:(rank(x[1]),x[2],x[1]))
    stats['files']=len(files)
    with (out/'inventory.tsv').open('w',encoding='utf-8',newline='') as a,(out/'resources.tsv').open('w',encoding='utf-8',newline='') as b,(out/'matches.tsv').open('w',encoding='utf-8',newline='') as c,(out/'errors.tsv').open('w',encoding='utf-8',newline='') as d:
        inv,res,hit,err=[csv.writer(x,delimiter='\t') for x in (a,b,c,d)]
        inv.writerow(['path','bytes','priority'])
        res.writerow(['archive','resource','type','fragment_index','fragment','raw_bytes','packed_bytes','compression'])
        hit.writerow(['file','resource','fragment','kind','encoding','byte_offset','match','context'])
        err.writerow(['file','resource','error'])
        def scan(blob,path,resource,tag):
            for enc,start,unit in [('latin-1',0,1),('utf-16-le',0,2),('utf-16-le',1,2)]:
                s=blob[start:].decode(enc,errors='replace')
                for label,pat in [('name',NAME),('assignment',ASSIGN)]:
                    for i,m in enumerate(pat.finditer(s)):
                        if i>=32:break
                        ctx=re.sub(r'[^\x20-\x7e]','.',s[max(0,m.start()-80):m.end()+100])
                        hit.writerow([path,resource,tag,label,enc,start+m.start()*unit,m.group(),ctx]);stats[label+'_hits']+=1
        for p,n,size in files:inv.writerow([n,size,rank(n)])
        # Index all ERP directories first, without reading payloads.
        candidates=[]
        for p,n,size in files:
            if p.suffix.lower()!='.erp':continue
            stats['archives']+=1
            try:
                with p.open('rb') as f:
                    for name,kind,frags in index(f,size):
                        stats['resources']+=1
                        r=rank(n);hint=bool(KEY.search(name+' '+kind))
                        chosen=(hint or r<2) and not SKIP.search(name) and r!=3
                        for j,tag,off,raw,packed,alg in frags:
                            if chosen or hint:res.writerow([n,name,kind,j,tag,raw,packed,hex(alg)])
                            if chosen and 0<raw<=MAX and 0<packed<=MAX:
                                candidates.append((0 if hint else 1,p,n,name,j,tag,off,raw,packed,alg))
            except Exception as e:stats['archive_errors']+=1;err.writerow([n,'',str(e)])
            if stats['archives']%1000==0:print('Indexed ERP archives:',stats['archives'],flush=True)
        # Read loose candidate data, not executable files or user saves.
        for p,n,size in files:
            if p.suffix.lower() not in DATA or rank(n)>1 or not 0<size<=MAX:continue
            if stats['loose_bytes']+size>budget//4:stats['skipped_budget']+=1;continue
            try:
                blob=p.read_bytes();stats['loose_bytes']+=len(blob);scan(blob,n,'','')
            except Exception as e:err.writerow([n,'',str(e)])
        # Prioritize resource names, then small payloads; decompressed budget.
        candidates.sort(key=lambda x:(x[0],x[7],x[2],x[4]))
        for _,p,n,name,j,tag,off,raw,packed,alg in candidates:
            if stats['expanded_bytes']+raw>budget:stats['skipped_budget']+=1;continue
            try:
                with p.open('rb') as f:f.seek(off);blob=decode(read(f,packed),raw,alg)
                stats['expanded_bytes']+=len(blob);stats['fragments']+=1;scan(blob,n,name,str(j)+':'+tag)
            except Exception as e:
                if alg in (3,16,17) and zstd is None:stats['missing_zstd']+=1
                err.writerow([n,name,str(e)])
            if stats['fragments'] and stats['fragments']%1000==0:print('Decoded:',stats['fragments'],'name hits:',stats['name_hits'],flush=True)
    stats['zstandard_available']=zstd is not None
    stats['note']='String matches are leads, not verified driver IDs. Other package formats and hashed IDs are not decoded.'
    (out/'summary.json').write_text(json.dumps(stats,indent=2),encoding='utf-8')
    with zipfile.ZipFile(str(out)+'.zip','w',zipfile.ZIP_DEFLATED) as z:
        for p in out.iterdir():z.write(p,p.name)
    print(json.dumps(stats,indent=2));print('Send:',str(out)+'.zip')
if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('game_root',type=pathlib.Path);a.add_argument('--budget-mib',type=int,default=1024);x=a.parse_args()
    if not x.game_root.is_dir() or not 32<=x.budget_mib<=8192:a.error('valid game directory and budget 32–8192 MiB required')
    if zstd is None:print('WARNING: zstandard not installed; Zstd fragments will be skipped.')
    main(x.game_root.resolve(),x.budget_mib*1024*1024)
