# SPDX-License-Identifier: GPL-3.0-only
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent.resolve()))
from forge import *

bone=mat("Pearl grey ABS","c3c4bd",.46,.025,.09)
skirt=mat("Smoke grey base","777a7a",.48,.02,.1)
ledge=mat("Shadow grey","4e5056",.39,.1,.07)
char=mat("Carbon inserts","282832",.42,.09,.07)
lip=mat("Cartridge moulding","949692",.48,.05,.06)
ink=mat("Carmine pad print","b40421",.53)
sharp=mat("Dark pad print","212229",.48)
needle=mat("Ruby pointer","d3192c",.37)
power=mat("Status lens","ff2410",.22,.08,0,2.3)
cap=mat("Slate cap","42464b",.45,.29,.025)

box('Lower shell',600,260,-29,1122,447,52,30,skirt,bevel=8)
box('Mould seam',600,260,-22,1130,451,10,28,void,bevel=3)
box('Upper shell',600,260,0,1140,462,26,25,bone,bevel=6)
box('Charcoal rail',1000,260,2,212,460,7,4,char,bevel=1.5)
for x in [899,1101]:
    box('Seal',x,260,2.4,2,449,1,1,void)
box('Vented insert',1000,162,4,172,212,3,5,void)
for j in range(17):
    box('Vent rib',1000,64+12.1*j,8,168,7,5,1.3,ledge,'Vents',1.2)
box('LED socket',1000,299,4,60,11,2,4,black)
box('LED',1000,299,5,43,5.5,2,1.6,power)
key(950,385,3,36,red,True)
key(1050,385,3,36,red,False)

text('Ayaori',182,85,1,28,ink,font='NotoSansDisplay-Bold',spacing=1.02)
text('Nessie',171,140,1,54,sharp,font='NotoSansDisplay-Bold',spacing=.94,width=202)
for x in [76,87,98]:
    box('Accent stripe',x,85,1,5,19,1.4,.75,ink,'Lettering',.28,-.35)
slot(590,123,1,512,112,lip,red)
text('Square lead',590,126,14.4,31,warm,studio)
box('Tooling seam',458,211,.6,794,1.9,.8,.8,lip)
for x,y in [(61,58),(1138,58),(61,462),(1138,462)]:screw(x,y,.8)
for j,(x,turn,title,value) in enumerate([
    (154,76,'OUTPUT','78 %'),(356,45,'DUTY','50 %'),
    (558,81,'LEVEL','12 / 15'),(760,-110,'STEPS','OFF')]):
    dial(x,341,.2,56,turn,sharp,cap,needle)
    text(title,x,241,1,15,sharp,studio,spacing=1.2)
    text(value,x,434,1,22,sharp,studio)
finish('Nessie')
