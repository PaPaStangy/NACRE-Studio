# Assemble la fenêtre de Nacre Studio (ui/) en une seule page : sortie/fenetre.html
from pathlib import Path
r=Path(__file__).parent.parent;u=r/'ui';lis=lambda f:(u/f).read_text(encoding='utf-8')
s=lis('fenetre.html')
for k,v in {'CSS':lis('style.css').replace('@@FONT@@',lis('police.css')),'WD':lis('nom.svg'),'DEFS':lis('logo.svg'),'GL':lis('icones.js')}.items():
    assert f'@@{k}@@' in s,k
    s=s.replace(f'@@{k}@@',v)
assert '@@' not in s
(r/'sortie').mkdir(exist_ok=True);(r/'sortie/fenetre.html').write_text(s,encoding='utf-8')
