using System;
using System.Text;
// Monte Carlo of the grey-box distance rules (KAN-16). Mirrors RhythmCombatController as of 9 Dec 2026.
public static class Sim3 {
  public static int RetreatStep = 1;
  static int[] N = {3,5,7}; static int[] Full = {28,54,72}; static double[] Pct = {0.10,0.45,0.55};
  static int[] Cap = {1,2,2}; static int[] Reach = {2,3,1}; static int[] CloseAt = {0,3,0};
  static int[][][] EAtk = {
    new[]{ new[]{12}, new[]{6,6}, new[]{12} },
    new[]{ new[]{3,3,2}, new[]{2,3,3}, new[]{2,2,2,2} },
    new[]{ new[]{7,8}, new[]{15}, new[]{8,7} } };
  static int[] EHp = {150,90,220}; static int[] EReach = {2,5,1}; static int[] EXp = {20,30,50};
  static double[] ERetreat = {0,0.45,0}; static double[] EFlee = {0,0.7,0};
  static string[] EN = {"Grunt","Trickster","Brute"};
  static string[] PN = {"Walk in, then Storm Chain","Broken Beat to lunge in, then Storm Chain","Quick Strike only","Broken Beat only","Lunge in, then Quick Strike"};
  static int Dmg(int a,int landed){ if(landed>=N[a]) return Full[a]; return (int)Math.Round(Full[a]*Pct[a]*landed/N[a], MidpointRounding.AwayFromZero); }
  // returns -1 = step closer, else attack index
  static int Policy(int p,int d){
    switch(p){
      case 0: return d>1 ? -1 : 2;
      case 1: return d==1 ? 2 : (d<=3 ? 1 : -1);
      case 2: return d>2 ? -1 : 0;
      case 3: return d>3 ? -1 : 1;
      default: return d>3 ? -1 : (d==3 ? 1 : 0);
    }
  }
  public static string Run(int fights,int seed,double[] q,double qAlt,double pParry,double pDodge,int startD,double retreat,double flee){
    var rng=new Random(seed); var sb=new StringBuilder();
    for(int e=0;e<3;e++) for(int p=0;p<5;p++) for(int def=0;def<2;def++){
      int wins=0,fled=0,lost=0; long turns=0,hpEnd=0,xp=0,enemyTurns=0,enemyAttacks=0;
      for(int f=0;f<fights;f++){
        int hero=100,enemy=EHp[e],d=startD,pool=e==0?1:3,timer=0,t=0; bool over=false;
        while(!over && t<200){
          t++;
          int act=Policy(p,d);
          if(act<0){ d--; }
          else {
            int a=act, alts;
            if(e==1) alts=Math.Min(Math.Min(rng.Next(1,3),pool),Cap[a]); else alts=Math.Min(pool,Cap[a]);
            pool-=alts;
            bool[] alt=new bool[N[a]]; int placed=0; while(placed<alts){ int i=rng.Next(N[a]); if(!alt[i]){alt[i]=true;placed++;} }
            int landed=0; for(int i=0;i<N[a];i++){ if(rng.NextDouble() < (alt[i]?Math.Min(q[a],qAlt):q[a])){ landed++; if(CloseAt[a]==landed && d>1) d--; } else break; }
            enemy-=Dmg(a,landed);
            if(e==1) pool=Math.Min(3,pool+1);
            else if(pool==0){ timer++; if(timer>=(e==2?4:2)){ pool=e==2?3:1; timer=0; } }
            if(enemy<=0){ wins++; xp+=EXp[e]; over=true; break; }
          }
          // enemy acts
          enemyTurns++;
          double rc = e==1 ? retreat : 0;
          if(rc>0 && d<6 && rng.NextDouble()<rc){
            d=Math.Min(6,d+RetreatStep);
            if(d>=6 && rng.NextDouble()<(e==1?flee:0)){
              fled++; double share=(double)(EHp[e]-Math.Max(0,enemy))/EHp[e];
              xp+=(long)Math.Round(EXp[e]*share*(0.5+0.05*Math.Min(t,10))); over=true; break;
            }
            continue;
          }
          if(d>EReach[e]){ d--; continue; }
          enemyAttacks++;
          int[] hs=EAtk[e][rng.Next(3)]; bool allParried=true, dodged=false;
          for(int h=0;h<hs.Length && hero>0;h++){
            if(def==0){ if(rng.NextDouble()<pParry){} else { allParried=false; hero-=hs[h]; } }
            else { allParried=false; if(rng.NextDouble()<pDodge) dodged=true; else hero-=hs[h]; }
          }
          if(hero<=0){ lost++; over=true; break; }
          if(allParried){ enemy-=Math.Min(8*hs.Length,12); if(enemy<=0){ wins++; xp+=EXp[e]; over=true; break; } }
          if(dodged && d<6) d++;
        }
        turns+=t; hpEnd+=Math.Max(0,hero);
      }
      sb.AppendFormat("{0,-9} | {1,-42} | {2,-5} | win {3,5:0.0}% fled {4,5:0.0}% lost {5,5:0.0}% | turns {6,5:0.0} | hero hp {7,3:0} | xp {8,4:0.0} | enemy attacked on {9,3:0}% of its turns\n",
        EN[e],PN[p],def==0?"parry":"dodge",100.0*wins/fights,100.0*fled/fights,100.0*lost/fights,(double)turns/fights,(double)hpEnd/fights,(double)xp/fights,100.0*enemyAttacks/Math.Max(1,enemyTurns));
    }
    return sb.ToString();
  }
}
