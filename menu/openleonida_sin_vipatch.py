# Todo en UNO v9 (LenonART, 2026-12-27): run inside an unpacked openleonida-dual folder, then sh compilar.sh
def R(p,a,b,n=1):
    s=open(p,encoding='utf-8').read(); assert s.count(a)==n,(p,a,s.count(a)); open(p,'w',encoding='utf-8').write(s.replace(a,b))
S='LeonidaMenu/src/'; M=S+'tables/menu_pages.c'
R(M,'    {0, 0, 30, 0, 0, "No clothing", 0, 0, 0, 0, 0, 0, 0},\n','')
R(M,'kPlayer[3]','kPlayer[2]'); R(M,'{ kPlayer, 3u }','{ kPlayer, 2u }'); R(S+'tables.h','kPlayer[3]','kPlayer[2]')
s=open(M).read(); a=s.index('    {6, 0, 0, 0, 0, "Lens & screen"'); b=s.index('\n};',a)+1; open(M,'w').write(s[:a]+s[b:])
R(M,'kPostFx[9]','kPostFx[4]'); R(M,'{ kPostFx, 9u }','{ kPostFx, 4u }'); R(S+'tables.h','kPostFx[9]','kPostFx[4]')
R(S+'hooks.c','\tnoclothing_tick();\n\tvisual_tick();\n','')
L='LeonidaLoader/source/main.c'
R(L,'#define PS5DEBUG_PORT 744','#define PS5DEBUG_PORT 745 /* LenonART: the launcher answers these requests itself */')
R(L,'i < (version ? 0 : VISUAL_SITE_COUNT)','i < 0 /* LenonART: VI-Patch toggles removed, no code page is unlocked */')
