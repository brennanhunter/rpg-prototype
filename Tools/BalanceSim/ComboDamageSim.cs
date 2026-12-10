using System;
using System.Text;
public static class Sim {
  static int[] N = {3,5,7}; static int[] Full = {24,66,100}; static double[] Pct = {0.10,0.55,0.70};
  static int[] Cap = {1,2,2};
  static double[] BaseQ = {0.95,0.77,0.867};
  static int[][] EHits = { new[]{12}, new[]{3,3,2}, new[]{7,8} };
  static double[][] EParry = { new[]{0.60}, new[]{0.375,0.375,0.875}, new[]{0.63,0.43} };
  static int[] EHp = {150,90,220};
  static int Dmg(int a,int landed){ if(landed>=N[a]) return Full[a]; return (int)Math.Round(Full[a]*Pct[a]*landed/N[a], MidpointRounding.AwayFromZero); }
  public static string Run(int fights, int seed, int[] fullOverride, double[] pctOverride, int[] hpOverride, double[] qOverride){
    if(fullOverride!=null) Full=fullOverride; if(pctOverride!=null) Pct=pctOverride; if(hpOverride!=null) EHp=hpOverride; if(qOverride!=null) BaseQ=qOverride;
    var rng=new Random(seed); var sb=new StringBuilder();
    double[] skill={-0.10,-0.05,0,0.05,0.10}; double[] pmul={0.70,0.85,1.0,1.15,1.30}; double[] palts={0.5,0.65,0.8};
    string[] en={"Grunt","Trick","Brute"};
    foreach(double pa in palts) for(int s=0;s<5;s++) for(int e=0;e<3;e++){
      sb.AppendFormat("pAlt {0:0.00} skill {1,5:+0.00;-0.00} {2} |", pa, skill[s], en[e]);
      for(int a=0;a<3;a++){
        double q=Math.Min(0.99,BaseQ[a]+skill[s]); double qa=Math.Min(q, pa+skill[s]);
        int wins=0; long turns=0, hp=0, dmg=0, tAll=0;
        for(int f=0;f<fights;f++){
          int hero=100, enemy=EHp[e]; int pool = e==0?1:3; int timer=0; int t=0;
          while(hero>0 && enemy>0 && t<80){
            t++;
            int alts=0;
            if(e==0){ alts=Math.Min(pool,Cap[a]); pool-=alts; }
            else if(e==1){ alts=Math.Min(Math.Min(rng.Next(1,3),pool),Cap[a]); pool-=alts; }
            else { alts=Math.Min(pool,Cap[a]); pool=0; }
            bool[] alt=new bool[N[a]]; int placed=0; while(placed<alts){ int i=rng.Next(N[a]); if(!alt[i]){alt[i]=true;placed++;} }
            int landed=0; for(int i=0;i<N[a];i++){ if(rng.NextDouble() < (alt[i]?qa:q)) landed++; else break; }
            int d=Dmg(a,landed); enemy-=d; dmg+=d;
            if(e==1){ pool=Math.Min(3,pool+1); }
            else if(e==0){ if(pool<1){ timer++; if(timer>=2){pool=1;timer=0;} } }
            else { if(pool<3){ timer++; if(timer>=4){pool=3;timer=0;} } }
            if(enemy<=0) break;
            bool allParried=true; int[] hs=EHits[e];
            for(int h=0;h<hs.Length && hero>0;h++){ double pp=Math.Min(0.95,EParry[e][h]*pmul[s]); if(rng.NextDouble()<pp){} else { allParried=false; hero-=hs[h]; } }
            if(hero>0 && allParried) enemy-=Math.Min(8*hs.Length,12);
          }
          tAll+=t;
          if(enemy<=0 && hero>0){ wins++; turns+=t; hp+=hero; }
        }
        sb.AppendFormat(" {0}: win {1,3:0}% turns {2,4:0.0} hp {3,3:0} dpt {4,4:0.0} |", "QBS"[a], 100.0*wins/fights, wins>0?(double)turns/wins:0, wins>0?(double)hp/wins:0, (double)dmg/tAll);
      }
      sb.AppendLine();
    }
    return sb.ToString();
  }
}
