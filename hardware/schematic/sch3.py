from sch2 import *
from matplotlib.patches import Rectangle, Polygon, Circle
# Power symbols use named nets so isolated drawn segments on the same rail are
# merged by verify(), while the symbol graphics themselves are not wires.
def vcc(s,x,y,name,d='u'):
    sg=1 if d=='u' else -1
    s.L((x,y),(x,y+sg*1.0)); s.L((x-1.3,y+sg*1.0),(x+1.3,y+sg*1.0),lw=1.6)
    s.T(x,y+sg*2.1,name,ha='center',fs=6.6,color='#7A0000',fontweight='bold')
    s.pins.append(('NET:'+name,(float(x),float(y))))
Sheet.vcc=vcc
def npnm(s,ref,b,cx,lab=''):
    """mirrored NPN: base on the right"""
    bx,by=b; bar=bx-1.6
    c=(cx,by+3.5); e=(cx,by-3.5)
    s.P(ref,'B',*b); s.P(ref,'C',*c); s.P(ref,'E',*e)
    s.L(b,(bar,by)); s.L((bar,by-2),(bar,by+2),lw=2)
    s.L((bar,by+0.9),(cx,by+2.6),c); s.L((bar,by-0.9),(cx,by-2.6),e)
    s.ax.annotate('',xy=(cx,by-2.6),xytext=(bar-0.5,by-1.2),arrowprops=dict(arrowstyle='-|>',lw=0.9,color='k'))
    s.ax.add_patch(Circle(((bar+cx)/2-0.2,by),2.9,fill=False,ec='k',lw=0.9))
    if lab: s.T(cx-1.0,by+4.6,lab,ha='right',fs=7.2)
Sheet.npnm=npnm
