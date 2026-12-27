import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Polygon, Circle
import itertools
FS=8.0
EPS=1e-6
# Drawing and electrical geometry are deliberately recorded separately:
# only W adds wire segments; graphic lines inside symbols must not create nets.
class Sheet:
    def __init__(s,title,w=120,h=80,y0=-8):
        s.fig,s.ax=plt.subplots(figsize=(w/10.5,h/10.5))
        ax=s.ax; ax.set_xlim(0,w); ax.set_ylim(y0,y0+h); ax.set_aspect('equal'); ax.axis('off')
        ax.add_patch(Rectangle((0.3,y0+0.3),w-0.6,h-0.6,fill=False,lw=0.8,ec='0.5'))
        ax.text(1.5,y0+h-1.5,title,fontsize=10,fontweight='bold',va='top')
        s.segs=[]; s.pins=[]; s.dots=[]; s.title=title
    # ---------- primitives
    def W(s,*p,draw=True):
        for a,b in zip(p,p[1:]):
            if abs(a[0]-b[0])>EPS and abs(a[1]-b[1])>EPS: raise ValueError('non-orthogonal wire %s %s'%(a,b))
            s.segs.append((tuple(map(float,a)),tuple(map(float,b))))
        if draw: s.ax.plot([q[0] for q in p],[q[1] for q in p],color='k',lw=1.2,solid_capstyle='round',zorder=2)
    def L(s,*p,lw=1.2,c='k',ls='-',z=3):  # graphic line (not a wire)
        s.ax.plot([q[0] for q in p],[q[1] for q in p],color=c,lw=lw,ls=ls,zorder=z)
    def T(s,x,y,t,ha='left',va='center',fs=FS,**k): s.ax.text(x,y,t,ha=ha,va=va,fontsize=fs,zorder=6,**k)
    def P(s,ref,pin,x,y): s.pins.append((ref+'.'+pin,(float(x),float(y))))
    def dot(s,x,y): s.dots.append((float(x),float(y))); s.ax.add_patch(Circle((x,y),0.45,color='k',zorder=5))
    def label(s,name,x,y,side='r'):
        ha={'r':'left','l':'right','u':'center','d':'center'}[side]
        dx={'r':0.5,'l':-0.5,'u':0,'d':0}[side]; dy={'r':0,'l':0,'u':1.3,'d':-1.3}[side]
        s.ax.text(x+dx,y+dy,name,ha=ha,va='center',fontsize=FS-0.8,zorder=7,bbox=dict(boxstyle='round,pad=0.22',fc='#EAF2FB',ec='#2B5797',lw=0.8))
        s.pins.append(('NET:'+name,(float(x),float(y))))
    def nc(s,x,y,ref,pin):
        s.L((x-0.6,y-0.6),(x+0.6,y+0.6)); s.L((x-0.6,y+0.6),(x+0.6,y-0.6)); s.pins.append(('NC:'+ref+'.'+pin,(x,y)))
    def gnd(s,x,y):
        s.L((x,y),(x,y-0.8)); s.L((x-1.4,y-0.8),(x+1.4,y-0.8),lw=1.5); s.L((x-0.9,y-1.35),(x+0.9,y-1.35)); s.L((x-0.4,y-1.9),(x+0.4,y-1.9))
        s.pins.append(('NET:GND',(float(x),float(y))))
    def term(s,ref,pin,x,y,lab=None,lpos='u'):
        s.ax.add_patch(Circle((x,y),0.65,fc='white',ec='k',lw=1.2,zorder=6)); s.P(ref,pin,x,y)
        if lab: s.T(x,y+(2 if lpos=='u' else -2),lab,ha='center',fs=7.2)
    # ---------- two-terminal parts (axis aligned)
    def _two(s,ref,p1,p2,pins,body,lab,side):
        (x1,y1),(x2,y2)=p1,p2
        s.P(ref,pins[0],x1,y1); s.P(ref,pins[1],x2,y2)
        vert=abs(x1-x2)<EPS
        if vert:
            m=(y1+y2)/2; hl=min(2.5,abs(y1-y2)/2-0.4); sg=1 if y1>y2 else -1
            s.L((x1,y1),(x1,m+sg*hl)); s.L((x1,m-sg*hl),(x1,y2))
        else:
            m=(x1+x2)/2; hl=min(2.5,abs(x1-x2)/2-0.4); sg=1 if x2>x1 else -1
            s.L((x1,y1),(m-sg*hl,y1)); s.L((m+sg*hl,y1),(x2,y2))
        body(vert,m,hl)
        if lab:
            if vert: s.T(x1+(1.6 if side=='r' else -1.6),m,lab,ha='left' if side=='r' else 'right',fs=7.2)
            else: s.T(m,y1+(1.6 if side=='u' else -1.6),lab,ha='center',va='bottom' if side=='u' else 'top',fs=7.2)
    def R(s,ref,p1,p2,lab='',side='r',kind='res'):
        x0,y0=p1
        def body(vert,m,hl):
            if vert: xy=(x0-0.9,m-hl);wh=(1.8,2*hl)
            else: xy=(m-hl,y0-0.9);wh=(2*hl,1.8)
            s.ax.add_patch(Rectangle(xy,*wh,fc='white',ec='k',lw=1.2,zorder=4))
            if kind=='fuse':
                if vert: s.L((x0,m-hl),(x0,m+hl),z=5)
                else: s.L((m-hl,y0),(m+hl,y0),z=5)
            if kind=='mov':
                if vert: s.L((x0-1.5,m-hl-0.6),(x0-0.9,m-hl-0.6),(x0+0.9,m+hl+0.6),(x0+1.5,m+hl+0.6),z=5)
                else: s.L((m-hl-0.6,y0+1.5),(m-hl-0.6,y0+0.9),(m+hl+0.6,y0-0.9),(m+hl+0.6,y0-1.5),z=5)
            if kind=='ntc':
                pass
        s._two(ref,p1,p2,('1','2'),body,lab,side)
    def C(s,ref,p1,p2,lab='',side='r',polar=False):
        x0,y0=p1
        def body(vert,m,hl):
            if vert:
                s.L((x0,m+0.5),(x0,m+hl)) if False else None
                s.L((x0,p1[1]),(x0,m+0.5)) ; s.L((x0,m-0.5),(x0,p2[1]))
                s.L((x0-1.5,m+0.5),(x0+1.5,m+0.5),lw=2,z=5); s.L((x0-1.5,m-0.5),(x0+1.5,m-0.5),lw=2,z=5)
                if polar: s.T(x0-1.9,m+1.5,'+',fs=7)
            else:
                s.L((p1[0],y0),(m-0.5,y0)); s.L((m+0.5,y0),(p2[0],y0))
                s.L((m-0.5,y0-1.5),(m-0.5,y0+1.5),lw=2,z=5); s.L((m+0.5,y0-1.5),(m+0.5,y0+1.5),lw=2,z=5)
                if polar: s.T(m-1.6,y0+1.8,'+',fs=7)
        s._two(ref,p1,p2,('+','-') if polar else ('1','2'),body,lab,side)
    def D(s,ref,a,k,lab='',side='r',kind='diode'):
        def body(vert,m,hl):
            if vert:
                x0=a[0]; up=k[1]>a[1]; t= 1 if up else -1
                base=m-t*1.1; tip=m+t*1.0
                s.L((x0,a[1]),(x0,base)); s.L((x0,tip),(x0,k[1]))
                s.ax.add_patch(Polygon([(x0-1.2,base),(x0+1.2,base),(x0,tip)],fc='white',ec='k',lw=1.2,zorder=4))
                s.L((x0-1.2,tip),(x0+1.2,tip),lw=1.5,z=5)
                if kind=='zener': s.L((x0-1.2,tip),(x0-1.6,tip-t*0.5),z=5); s.L((x0+1.2,tip),(x0+1.6,tip+t*0.5),z=5)
                if kind=='schottky': s.L((x0-1.2,tip),(x0-1.2,tip-t*0.5),z=5); s.L((x0+1.2,tip),(x0+1.2,tip+t*0.5),z=5)
                if kind=='led':
                    for dy in (0.3,-0.8):
                        s.ax.annotate('',xy=(x0+2.8,m+dy+0.9),xytext=(x0+1.5,m+dy),arrowprops=dict(arrowstyle='->',lw=0.8))
            else:
                y0=a[1]; rt=k[0]>a[0]; t=1 if rt else -1
                base=m-t*1.1; tip=m+t*1.0
                s.L((a[0],y0),(base,y0)); s.L((tip,y0),(k[0],y0))
                s.ax.add_patch(Polygon([(base,y0-1.2),(base,y0+1.2),(tip,y0)],fc='white',ec='k',lw=1.2,zorder=4))
                s.L((tip,y0-1.2),(tip,y0+1.2),lw=1.5,z=5)
                if kind=='zener': s.L((tip,y0+1.2),(tip+t*0.5,y0+1.6),z=5); s.L((tip,y0-1.2),(tip-t*0.5,y0-1.6),z=5)
                if kind=='schottky': s.L((tip,y0+1.2),(tip+t*0.5,y0+1.2),z=5); s.L((tip,y0-1.2),(tip-t*0.5,y0-1.2),z=5)
        (x1,y1),(x2,y2)=a,k
        s.P(ref,'A',x1,y1); s.P(ref,'K',x2,y2)
        vert=abs(x1-x2)<EPS; m=(y1+y2)/2 if vert else (x1+x2)/2
        body(vert,m,0)
        if lab:
            if vert: s.T(x1+(1.8 if side=='r' else -1.8)+(1.6 if kind=='led' and side=='r' else 0),m,lab,ha='left' if side=='r' else 'right',fs=7.2)
            else: s.T(m,y1+(1.8 if side=='u' else -1.8),lab,ha='center',va='bottom' if side=='u' else 'top',fs=7.2)
    def coil(s,ref,p1,p2,lab='',side='r'):
        x0=p1[0]; m=(p1[1]+p2[1])/2
        s.P(ref,'1',*p1); s.P(ref,'2',*p2)
        s.L(p1,(x0,m+3)); s.L((x0,m-3),p2)
        s.ax.add_patch(Rectangle((x0-1.5,m-3),3,6,fc='white',ec='k',lw=1.2,zorder=4)); s.L((x0-1.5,m-3),(x0+1.5,m+3),z=5)
        if lab: s.T(x0+(2.2 if side=='r' else -2.2),m,lab,ha='left' if side=='r' else 'right',fs=7.2)
    def contact(s,ref,p1,p2,lab=''):
        s.P(ref,'1',*p1); s.P(ref,'2',*p2)
        if abs(p1[1]-p2[1])<EPS:
            s.ax.add_patch(Circle(p1,0.55,fc='white',ec='k',zorder=5)); s.ax.add_patch(Circle(p2,0.55,fc='white',ec='k',zorder=5))
            s.L((p1[0]+0.5,p1[1]+0.2),(p2[0]-0.3,p2[1]+1.8),lw=1.4)
            if lab: s.T((p1[0]+p2[0])/2,p1[1]+3,lab,ha='center',fs=7.2)
        else:
            s.ax.add_patch(Circle(p1,0.55,fc='white',ec='k',zorder=5)); s.ax.add_patch(Circle(p2,0.55,fc='white',ec='k',zorder=5))
            top,bot=(p1,p2) if p1[1]>p2[1] else (p2,p1)
            s.L((top[0],top[1]-0.5),(top[0]+1.8,bot[1]+0.4),lw=1.4)
            if lab: s.T(top[0]+2.4,(p1[1]+p2[1])/2,lab,fs=7)
    def npn(s,ref,b,cx,lab=''):
        bx,by=b; bar=bx+1.6
        c=(cx,by+3.5); e=(cx,by-3.5)
        s.P(ref,'B',*b); s.P(ref,'C',*c); s.P(ref,'E',*e)
        s.L(b,(bar,by)); s.L((bar,by-2),(bar,by+2),lw=2)
        s.L((bar,by+0.9),(cx,by+2.6),c); s.L((bar,by-0.9),(cx,by-2.6),e)
        s.ax.annotate('',xy=(cx,by-2.6),xytext=(bar+0.5,by-1.2),arrowprops=dict(arrowstyle='-|>',lw=0.9,color='k'))
        s.ax.add_patch(Circle(((bar+cx)/2+0.2,by),2.9,fill=False,ec='k',lw=0.9))
        if lab: s.T(cx+1.0,by+4.6,lab,fs=7.2)
    def triac(s,ref,mt2,mt1,lab=''):
        (x1,y),(x2,_)=mt2,mt1; g=(x2-1.2,y-5)
        s.P(ref,'MT2',*mt2); s.P(ref,'MT1',*mt1); s.P(ref,'G',*g)
        a,b=x1+2.5,x2-2.5
        s.L(mt2,(a,y)); s.L((b,y),mt1)
        s.L((a,y-2.4),(a,y+2.4),lw=1.6); s.L((b,y-2.4),(b,y+2.4),lw=1.6)
        s.ax.add_patch(Polygon([(a,y+2.2),(a,y+0.15),(b,y+1.15)],fc='white',ec='k',lw=1.1,zorder=4))
        s.ax.add_patch(Polygon([(b,y-2.2),(b,y-0.15),(a,y-1.15)],fc='white',ec='k',lw=1.1,zorder=4))
        s.L((b,y-1.6),(g[0],y-3),g)
        s.T(x1,y+3.6,'MT2',fs=6.5); s.T(x2,y+3.6,'MT1',ha='right',fs=6.5); s.T(g[0]+0.6,g[1]+0.3,'G',fs=6.5)
        if lab: s.T(g[0]-1.4,y-6.5,lab,ha='right',va='top',fs=7.2)
        return g
    def nmos(s,ref,x,y,side,lab=''):   # D top, S bottom, gate on `side` (+1 right, -1 left)
        d=(x,y+4); so=(x,y-4); g=(x+side*4,y)
        s.P(ref,'D',*d); s.P(ref,'S',*so); s.P(ref,'G',*g)
        gx=x+side*2.4; cx=x+side*1.4
        s.L(g,(gx,y)); s.L((gx,y-2.4),(gx,y+2.4),lw=1.6)
        for a,b in ((y+1.6,y+2.6),(y-0.5,y+0.5),(y-2.6,y-1.6)): s.L((cx,a),(cx,b),lw=1.6)
        s.L((cx,y+2.1),(x,y+2.1),d); s.L((cx,y-2.1),(x,y-2.1),so); s.L((x,y),(x,y-2.1))
        s.ax.annotate('',xy=(cx+0.1*side,y),xytext=(x,y),arrowprops=dict(arrowstyle='-|>',lw=0.9,color='k'))
        dx=x-side*1.8
        s.L((x,y+3.2),(dx,y+3.2),(dx,y+0.9)); s.L((dx,y-0.9),(dx,y-3.2),(x,y-3.2))
        s.ax.add_patch(Polygon([(dx-0.8,y-0.9),(dx+0.8,y-0.9),(dx,y+0.5)],fc='white',ec='k',lw=1,zorder=4)); s.L((dx-0.8,y+0.6),(dx+0.8,y+0.6),lw=1.2)
        if lab: s.T(dx-side*1.2,y,lab,ha='right' if side>0 else 'left',fs=7.5)
    def switch_nc(s,ref,top,bot,lab=''):
        s.P(ref,'1',*top); s.P(ref,'2',*bot)
        s.ax.add_patch(Circle(top,0.55,fc='white',ec='k',zorder=5)); s.ax.add_patch(Circle(bot,0.55,fc='white',ec='k',zorder=5))
        s.L((top[0],top[1]-0.5),(top[0]+1.6,bot[1]-0.3),lw=1.4)
        if lab: s.T(top[0]+2.2,(top[1]+bot[1])/2,lab,fs=6.8)
    def box(s,ref,x0,y0,x1,y1,title,pins,fc='#FFF8E6',tfs=7.6,sub=None,ty=None):
        s.ax.add_patch(Rectangle((x0,y0),x1-x0,y1-y0,fc=fc,ec='k',lw=1.3,zorder=1))
        s.T((x0+x1)/2,ty if ty is not None else y0+0.72*(y1-y0),title,ha='center',fs=tfs,fontweight='bold')
        if sub: s.T((x0+x1)/2,y0+0.25*(y1-y0),sub,ha='center',fs=6.3,style='italic')
        for pin,(x,y,txt,pos) in pins.items():
            s.P(ref,pin,x,y)
            off={'t':(0,-1.4),'b':(0,1.4),'l':(1.0,0),'r':(-1.0,0)}[pos]
            ha={'t':'center','b':'center','l':'left','r':'right'}[pos]
            s.T(x+off[0],y+off[1],txt,ha=ha,fs=6.4)
    def barrier(s,y,x0,x1,txt_xy):
        s.L((x0,y),(x1,y),c='#C00000',ls=(0,(6,3)),lw=1.6,z=1)
        s.T(*txt_xy,'ISOLATION BOUNDARY\nClearance and creepage\nnot verified',fs=6.6,color='#C00000')
    def save(s,fn): s.fig.savefig(fn,dpi=200,bbox_inches='tight'); plt.close(s.fig)
    # ---------- connectivity
    def nets(s):
        # Build nodes from segment endpoints and component pins. A geometric
        # crossing is joined only when represented by a recorded point.
        pts=set()
        for a,b in s.segs: pts.add(a); pts.add(b)
        for _,p in s.pins: pts.add(p)
        pts=list(pts); idx={p:i for i,p in enumerate(pts)}
        par=list(range(len(pts)))
        def f(i):
            while par[i]!=i: par[i]=par[par[i]]; i=par[i]
            return i
        def u(i,j): par[f(i)]=f(j)
        def on(p,a,b):
            return (min(a[0],b[0])-EPS<=p[0]<=max(a[0],b[0])+EPS and min(a[1],b[1])-EPS<=p[1]<=max(a[1],b[1])+EPS
                    and abs((b[0]-a[0])*(p[1]-a[1])-(b[1]-a[1])*(p[0]-a[0]))<EPS)
        deg={p:0 for p in pts}; interior=[]
        for a,b in s.segs:
            u(idx[a],idx[b])
            for p in pts:
                if on(p,a,b):
                    u(idx[p],idx[a])
                    if p!=a and p!=b: interior.append(p)
                    deg[p]+=1
        groups={}
        for name,p in s.pins: groups.setdefault(f(idx[p]),[]).append(name)
        # Check visible junction dots separately from connectivity so a
        # logically connected branch is not ambiguous to a reader.
        branch={p:0 for p in pts}
        for a,b in s.segs:
            for p in pts:
                if on(p,a,b): branch[p]+= 1 if p in (a,b) else 2
        for name,p in s.pins:
            if not name.startswith(('NET:','NC:','J')) and branch.get(p,0)>0: branch[p]+=1
        issues=[]
        dotset=set(s.dots)
        for p,n in branch.items():
            if n>=3 and p not in dotset: issues.append('missing junction dot at %s'%(p,))
            if n<3 and p in dotset: issues.append('dot without junction at %s'%(p,))
        pinpts=set(p for _,p in s.pins)
        wb={p:0 for p in pts}
        for a,b in s.segs:
            for p in pts:
                if on(p,a,b): wb[p]+= 1 if p in (a,b) else 2
        for p,n in wb.items():
            if n==1 and p not in pinpts: issues.append('dangling wire end at %s'%(p,))
        for p,n in branch.items():
            if n==1 and p not in pinpts and False: issues.append('dangling wire end at %s'%(p,))
        for name,p in s.pins:
            if branch.get(p,0)==0 and not name.startswith('NC:'):
                if sum(1 for _,q in s.pins if q==p)==1: issues.append('unconnected pin %s at %s'%(name,p))
        return list(groups.values()),issues

def verify(sheets,expected):
    """merge nets across sheets by NET: labels, compare to expected {netname:set(pins)}"""
    allg=[];issues=[]
    for sh in sheets:
        g,iss=sh.nets(); allg+= [set(x) for x in g]; issues+=[sh.title[:30]+': '+i for i in iss]
    # Rail labels deliberately connect otherwise separate drawn segments.
    changed=True
    while changed:
        changed=False
        for i,j in itertools.combinations(range(len(allg)),2):
            if allg[i] and allg[j] and any(n.startswith('NET:') and n in allg[j] for n in allg[i]):
                allg[i]|=allg[j]; allg[j]=set(); changed=True
    got=[frozenset(n for n in g if not n.startswith('NET:') and not n.startswith('NC:')) for g in allg if g]
    got=[g for g in got if len(g)>1]
    exp={k:frozenset(v) for k,v in expected.items()}
    gotset=set(got); expset=set(exp.values())
    for k,v in exp.items():
        if v not in gotset:
            near=[g for g in got if g & v]
            issues.append('NET %s expected %s ; found %s'%(k,sorted(v),[sorted(x) for x in near]))
    for g in got:
        if g not in expset: issues.append('UNEXPECTED net %s'%sorted(g))
    return issues
