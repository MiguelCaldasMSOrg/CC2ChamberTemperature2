import sys; sys.path.insert(0,'.')
from sch3 import *
from matplotlib.patches import Rectangle
L,N=58,22
W_,H_,Y0=146,205,-124
GX=72.8   # triac gate / U2 pin 4 / U2 pin 2 column

# Coordinates define both the drawing and connectivity; move attached wire
# endpoints and pins together when changing a component.
def outline(s,x0,y0,x1,y1,txt,tx,ty,c='0.45'):
    s.ax.add_patch(Rectangle((x0,y0),x1-x0,y1-y0,fill=False,ec=c,ls='--',lw=1.0))
    s.T(tx,ty,txt,fs=7.2,color=c,fontweight='bold')

def mains(s):
    # ---------------- input, protection, PSU
    s.term('J1','1',4,L,'J1-1 L'); s.term('J1','2',4,N,'J1-2 N',lpos='d')
    s.T(1.6,40,'J1\n230 VAC\nin',fs=7.5)
    s.W((4,L),(8,L)); s.R('F1',(8,L),(16,L),'F1  6.3 A T, TR5',side='u',kind='fuse')
    s.W((16,L),(62,L))
    s.W((4,N),(100,N))
    s.dot(22,L); s.dot(22,N); s.W((22,L),(22,51)); s.R('RV1',(22,51),(22,29),'RV1\nS10K275',kind='mov'); s.W((22,29),(22,N))
    s.dot(30,L); s.W((30,L),(30,51)); s.R('F2',(30,51),(30,40),'F2\n1 A T\nTR5',kind='fuse'); s.W((30,40),(30,14))
    s.dot(38,N); s.W((38,N),(38,14))
    s.box('PS1',27,-2,41,14,'PS1 IRM-05-5',{'ACL':(30,14,'AC L','t'),'ACN':(38,14,'AC N','t'),'VP':(30,-2,'+Vo','b'),'VN':(38,-2,'-Vo','b')})
    s.term('J4','1',100,L,'J4-1 L_SW'); s.term('J4','2',100,N,'J4-2 N',lpos='d')
    s.ax.add_patch(Rectangle((104,18),15,46,fill=False,ec='0.45',ls='--',lw=0.9))
    s.T(111.5,62,'Off-board (chamber)',ha='center',fs=6.8,color='0.35')
    s.W((100,L),(110,L),(110,52)); s.switch_nc('TCO1',(110,52),(110,46),'TCO1\n100 °C\nNC')
    s.W((110,46),(110,40)); s.R('HTR1',(110,40),(110,28),'HTR1\n1000 W'); s.W((110,28),(110,N),(100,N))
    s.T(1.6,30,'PE: earth heater frame\nand any metal enclosure\ndirectly (not via PCB)',fs=6.3,color='0.3')
    # ---------------- triac + zero-cross opto
    g=s.triac('Q2',(62,L),(74,L),'Q2 BTA16-600BW')
    s.W((74,L),(100,L))
    s.dot(50,L); s.W((50,L),(50,48)); s.R('R3',(50,48),(50,34),'R3\n360R\n0.5 W',side='l'); s.W((50,34),(50,14))
    s.W(g,(g[0],44)); s.dot(g[0],44); s.W((g[0],44),(g[0],14))
    s.W((g[0],44),(80,44)); s.R('R4',(80,44),(80,53),'R4 330R'); s.W((80,53),(80,L)); s.dot(80,L)
    s.box('U2',46,-2,78,14,'U2 MOC3063 (zero-cross)',{'6':(50,14,'6','t'),'4':(g[0],14,'4','t'),'1':(50,-2,'1  A','b'),'2':(g[0],-2,'2  K','b')})
    # ---------------- relay contact in parallel with the triac
    s.dot(56,L); s.W((56,L),(56,65),(63,65)); s.contact('K1c',(63,65),(71,65)); s.T(88,65,'K1 contact 16 A\n(coil below)',fs=6.5)
    s.W((71,65),(86,65),(86,L)); s.dot(86,L)
    s.barrier(6,0.8,102,(1.4,1.4))
    # ---------------- proposed low-voltage side; isolation is not verified
    s.W((50,-2),(50,-4)); s.D('D1',(50,-10),(50,-4),'D1 red LED\n(heater on)',side='l',kind='led')
    s.W((50,-10),(50,-11)); s.R('R2',(50,-17),(50,-11),'R2 150R',side='l'); s.vcc(50,-17,'+5V','d')
    s.vcc(62,-6,'+5V','u'); s.W((62,-6),(62,-8)); s.dot(62,-8)
    s.coil('K1',(62,-8),(62,-16),''); s.T(59.8,-12,'K1 coil\nG2R-1-E\n5 V',ha='right',fs=6.0)
    s.dot(62,-16)
    s.D('D3',(67,-16),(67,-8),'',kind='diode'); s.T(68.2,-12,'D3',fs=6.2)
    s.W((62,-8),(67,-8)); s.W((62,-16),(67,-16))
    s.dot(30,-20); s.W((30,-20),(25,-20)); s.vcc(25,-20,'+5V','u')
    # J5: 4-way control connector on the mains board
    for pin,x in (('1',30),('2',38),('3',62),('4',GX)):
        s.term('J5',pin,x,-26)
    s.W((30,-2),(30,-26)); s.W((38,-2),(38,-26)); s.W((62,-16),(62,-26)); s.W((GX,-2),(GX,-26))
    s.T(77,-26,'J5:  1 +5V,  2 GND,\n3 COIL-,  4 OPTO_K',fs=5.8)
    outline(s,0.8,-29,102.5,68,'MAINS BOARD  (230 V above; isolation below not verified)',2,69.6,c='#8A2B00')

def control(s):
    # ---------------- 4-wire control cable J5 -> J6
    for pin,x in (('1',30),('2',38),('3',62),('4',GX)):
        s.term('J6',pin,x,-37); s.W((x,-26),(x,-37))
    s.T(78,-31.5,'4-wire control cable',fs=6.2,color='0.3'); s.T(78,-37,'J6',fs=6.4)
    # +5V entry and bulk decoupling
    s.W((30,-37),(30,-40)); s.dot(30,-40)
    s.W((30,-40),(33,-40)); s.C('C1',(33,-40),(33,-45),'',polar=True); s.gnd(33,-45)
    s.W((30,-40),(26,-40)); s.C('C2',(26,-40),(26,-45),''); s.gnd(26,-45)
    s.T(24.6,-42.5,'C2\n100n',ha='right',fs=5.6); s.T(34.4,-44.2,'C1\n100u',fs=5.6)
    s.W((30,-40),(30,-47.5))
    s.D('D8',(30,-47.5),(30,-54),'',kind='schottky'); s.T(28.6,-51,'D8\n1N5819',ha='right',fs=5.6)
    s.W((30,-54),(30,-60))
    s.W((38,-37),(38,-38.5)); s.gnd(38,-38.5)
    # ---------------- relay driver Q3 (emitter returns through Q1)
    s.W((62,-37),(62,-38.5))
    s.npn('Q3',(57,-42),62,''); s.T(63.4,-37.6,'Q3 BC337-25',fs=6.4)
    s.W((62,-45.5),(62,-47),(GX,-47)); s.dot(GX,-47)
    s.W((44,-42),(46,-42)); s.R('R7',(46,-42),(52,-42),'R7 1k',side='u'); s.W((52,-42),(57,-42))
    s.dot(54,-42); s.R('R8',(54,-42),(54,-48),''); s.T(52.8,-46.5,'R8\n10k',ha='right',fs=5.8); s.gnd(54,-48)
    # ---------------- triac opto driver Q1
    s.W((GX,-37),(GX,-48.5))
    s.npnm('Q1',(GX+5,-52),GX,''); s.T(GX-1.6,-56.6,'Q1\nBC337-25',ha='right',fs=6.2)
    s.W((GX,-55.5),(GX,-57)); s.gnd(GX,-57)
    s.W((GX+5,-52),(84,-52)); s.dot(81,-52); s.R('R6',(81,-52),(81,-57),''); s.T(82.2,-55,'R6 10k',fs=5.6); s.gnd(81,-57)
    s.R('R1',(84,-52),(90,-52),'R1 220R',side='u'); s.W((90,-52),(122,-52),(122,-64))
    # ---------------- heartbeat charge pump
    s.R('R23',(84,-64),(90,-64),'R23 150R',side='u'); s.W((90,-64),(91,-64))
    s.C('C8',(91,-64),(97,-64),'C8 10u',side='d',polar=True); s.W((97,-64),(101,-64))
    s.dot(99,-64); s.D('D6',(99,-70),(99,-64),'',kind='schottky'); s.T(100.2,-68.6,'D6',fs=6); s.gnd(99,-70)
    s.D('D7',(101,-64),(107,-64),'D7',side='u',kind='schottky')
    s.W((107,-64),(122,-64))
    s.dot(111,-64); s.C('C9',(111,-64),(111,-70),'',polar=True); s.T(112.3,-67,'C9\n10u',fs=5.8); s.gnd(111,-70)
    s.dot(117,-64); s.R('R22',(117,-64),(117,-70),''); s.T(118.3,-67,'R22\n4k7',fs=5.8); s.gnd(117,-70)
    s.T(91,-72.6,'D6, D7: BAT85S',ha='center',fs=5.6,color='0.3')
    # ---------------- J7: 10-way lid cable to the display board
    rows=[('1',-60,'5V','P1.14  5V'),('2',-65,'G1','P1.13  GND'),('3',-70,'3V3','P2.1  3V3'),('4',-76,'IO15','P2.7  GPIO15'),
          ('5',-82,'IO9','P2.12  GPIO9'),('6',-88,'IO12','P2.10  GPIO12'),('7',-93,'IO11','P2.9  GPIO11'),('8',-98,'IO13','P2.8  GPIO13'),
          ('9',-103,'IO14','P2.11  GPIO14'),('10',-108,'G2','P2.2  GND')]
    bp={k:(20,y,t,'r') for _,y,k,t in rows}
    s.box('U5',1.5,-114,20,-56,'',bp,fc='#F3F3F3')
    s.T(10.7,-55.2,'U5  Waveshare ESP32-S3-\nTouch-LCD-2 (on the lid)',ha='center',fs=5.6,fontweight='bold',va='bottom')
    s.T(2.3,-112.6,'Header pins P1/P2\n(schematic numbering)',fs=5.0,color='0.35')
    for pin,y,k,_ in rows:
        s.term('J7',pin,30,y); s.W((20,y),(30,y))
    s.T(25,-116.5,'10-wire lid cable -> J7',ha='center',fs=5.8,color='0.3')
    s.W((30,-65),(34,-65)); s.gnd(34,-65)
    s.W((30,-108),(34,-108)); s.gnd(34,-108)
    s.W((30,-70),(34,-70)); s.vcc(34,-70,'+3V3','d')
    s.W((30,-76),(44,-76),(44,-42))                     # RELAY
    s.W((30,-82),(78,-82),(78,-64),(84,-64))            # HEARTBEAT
    s.T(36,-74.8,'RELAY',fs=5.6,color='0.3'); s.T(50,-80.8,'HEARTBEAT',fs=5.6,color='0.3')
    for y,t in ((-88,'SCK'),(-93,'MOSI'),(-98,'MISO'),(-103,'CS')):
        s.W((30,y),(98,y)); s.T(64,y+1.1,t,ha='center',fs=5.6,color='0.3')
    # ---------------- MAX31865 module
    mp={'CLK':(98,-88,'CLK','l'),'SDI':(98,-93,'SDI','l'),'SDO':(98,-98,'SDO','l'),'CS':(98,-103,'CS','l'),
        'VIN':(106,-78,'VIN','t'),'GND':(106,-114,'GND','b'),'P1':(116,-86,'F+/RTD+','r'),'P2':(116,-94,'RTD-','r'),'P3':(116,-100,'F-','r')}
    s.box('M1',98,-114,116,-78,'M1\nMAX31865',mp,fc='#EEF6EE',ty=-108)
    s.W((106,-78),(106,-76)); s.vcc(106,-76,'+3V3','u')
    s.W((106,-114),(106,-116)); s.gnd(106,-116)
    for k,(pin,y) in enumerate((('P1',-86),('P2',-94),('P3',-100)),start=1):
        s.W((116,y),(124,y)); s.term('J2',str(k),124,y)
    s.T(124,-82.5,'J2',ha='center',fs=7)
    s.W((124,-86),(134,-86),(134,-87)); s.R('RT1',(134,-87),(134,-93),''); s.W((134,-93),(134,-94)); s.W((124,-94),(134,-94)); s.dot(134,-94); s.W((124,-100),(134,-100),(134,-94))
    s.ax.add_patch(Rectangle((128,-104),16,24,fill=False,ec='0.45',ls='--',lw=0.9))
    s.T(139.6,-90,'RT1\nPT1000\nClass A\n3-wire',ha='center',fs=5.8)
    s.T(107,-119.2,'PT1000 module, Rref 4.3k, 3-wire jumpers',ha='center',fs=5.8,color='0.3')
    s.T(46,-61.5,'Intended relay interlock via Q1;\nsingle-fault behavior is unverified.',fs=5.6,color='0.3')
    outline(s,22.5,-121,145,-33.5,'CONTROL BOARD',124,-35.6,c='#1F4E79')
    s.T(1.6,-122.6,'Rails use +5V / +3V3 / ground symbols; every signal connection is a drawn wire. Crossing wires without a dot are not connected.',fs=5.8,color='0.25')

def build():
    s=Sheet('Chamber heater controller - hybrid relay + triac, Waveshare ESP32-S3-Touch-LCD-2',w=W_,h=H_,y0=Y0)
    s.T(2,76.5,'UNVALIDATED: do not energise before qualified review. Do not connect USB with external power applied.',fs=6.4,color='#A00000',fontweight='bold')
    mains(s); control(s); return s

def expected():
    # Independent reference pin sets for comparing against extracted wire
    # connectivity. A match checks the drawing, not electrical safety.
    E={}
    E['L_IN']={'J1.1','F1.1'}
    E['N']={'J1.2','RV1.2','PS1.ACN','J4.2','HTR1.2'}
    E['L_PS']={'F2.2','PS1.ACL'}; E['HTR']={'TCO1.2','HTR1.1'}
    E['L_F']={'F1.2','RV1.1','F2.1','R3.1','Q2.MT2','K1c.1'}
    E['L_SW']={'Q2.MT1','R4.2','J4.1','TCO1.1','K1c.2'}
    E['OPTO_MT']={'R3.2','U2.6'}; E['GATE']={'Q2.G','U2.4','R4.1'}
    E['+5V']={'PS1.VP','J5.1','J6.1','C1.+','C2.1','D8.A','R2.1','K1.1','D3.K'}
    E['GND']={'PS1.VN','J5.2','J6.2','C1.-','C2.2','Q1.E','R6.2','C9.-','R22.2','D6.A','R8.2','M1.GND','J7.2','J7.10','U5.G1','U5.G2'}
    E['5V_DISP']={'D8.K','J7.1','U5.5V'}
    E['+3V3']={'U5.3V3','J7.3','M1.VIN'}
    E['LED']={'R2.2','D1.A'}; E['OPTO_A']={'D1.K','U2.1'}
    E['OPTO_K']={'U2.2','J5.4','J6.4','Q1.C','Q3.E'}
    E['COIL_LO']={'K1.2','D3.A','J5.3','J6.3','Q3.C'}
    E['Q3_B']={'R7.2','R8.1','Q3.B'}; E['RELAY']={'U5.IO15','J7.4','R7.1'}
    E['HB']={'U5.IO9','J7.5','R23.1'}; E['HB1']={'R23.2','C8.+'}; E['PX']={'C8.-','D6.K','D7.A'}
    E['PV']={'D7.K','C9.+','R22.1','R1.2'}; E['Q1_B']={'R1.1','R6.1','Q1.B'}
    E['SCK']={'U5.IO12','J7.6','M1.CLK'}; E['SDI']={'U5.IO11','J7.7','M1.SDI'}
    E['SDO']={'U5.IO13','J7.8','M1.SDO'}; E['CS']={'U5.IO14','J7.9','M1.CS'}
    E['RTD1']={'M1.P1','J2.1','RT1.1'}; E['RTD23']={'M1.P2','M1.P3','J2.2','J2.3','RT1.2'}
    return E

if __name__=='__main__':
    import matplotlib as mpl
    from sch2 import verify
    s=build(); iss=verify([s],expected())
    print('issues',len(iss)); [print('  ',i) for i in iss]
    # Stable SVG IDs and omitted timestamp make regenerated assets reproducible.
    mpl.rcParams['svg.hashsalt']='chamber-heater-schematic'
    s.fig.savefig('schematic.svg',bbox_inches='tight',metadata={'Date':None})
    s.save('schematic.png')
