#include "psr.hpp"
#include <bit>
#include <stdexcept>
namespace mq3::cpu {
namespace {
unsigned bank(unsigned m) {
 switch(m) {case 0x10:case 0x1f:return 0;case 0x11:return 1;case 0x12:return 2;case 0x13:return 3;case 0x17:return 4;case 0x1b:return 5;default:throw std::invalid_argument("invalid ARM mode");}
}
bool condition(unsigned c, unsigned p) {
 bool n=p>>31,z=(p>>30)&1,k=(p>>29)&1,v=(p>>28)&1;
 switch(c){case 0:return z;case 1:return !z;case 2:return k;case 3:return !k;case 4:return n;case 5:return !n;case 6:return v;case 7:return !v;case 8:return k&&!z;case 9:return !k||z;case 10:return n==v;case 11:return n!=v;case 12:return !z&&n==v;case 13:return z||n!=v;case 14:return true;default:throw std::invalid_argument("invalid condition");}
}
}
void switch_mode(GuestState& s,unsigned mode) {
 auto old=bank(s.cpsr&31), next=bank(mode);
 if(old!=next){s.bank_sp_lr[old]={s.r[13],s.r[14]};s.r[13]=s.bank_sp_lr[next][0];s.r[14]=s.bank_sp_lr[next][1];
 if((old==1)!=(next==1)){auto& save=old==1?s.bank_fiq:s.bank_common;auto& load=next==1?s.bank_fiq:s.bank_common;for(unsigned i=0;i<5;++i){save[i]=s.r[8+i];s.r[8+i]=load[i];}}}
 s.cpsr=(s.cpsr&~31u)|mode;
}
bool execute_psr(GuestState& s,std::uint32_t w){
 bool mrs=(w&0x0fbf0fffu)==0x010f0000u, imm=(w&0x0fb0f000u)==0x0320f000u, reg=(w&0x0fb0fff0u)==0x0120f000u;
 if(!mrs&&!imm&&!reg)throw std::invalid_argument("not PSR transfer");
 if(!condition(w>>28,s.cpsr))return false;
 if(s.cpsr&32)throw std::invalid_argument("not ARM state");
 auto mode=s.cpsr&31, b=bank(mode);bool saved=w&(1u<<22);
 if(saved&&!b)throw std::invalid_argument("no SPSR in mode");
 if(mrs){unsigned rd=(w>>12)&15;if(rd==15)throw std::invalid_argument("MRS PC");s.r[rd]=saved?s.bank_spsr[b]:s.cpsr;return true;}
 unsigned fields=(w>>16)&15;if(fields&6)throw std::invalid_argument("reserved PSR fields");
 if(reg&&(w&15)==15)throw std::invalid_argument("MSR PC");
 auto value=imm?std::rotr(w&255u,int(((w>>8)&15)*2)):s.r[w&15];
 unsigned mask=(fields&8)?0xf0000000u:0u;
 if((fields&1)&&mode!=0x10)mask|=255;
 auto old=saved?s.bank_spsr[b]:s.cpsr;auto next=(old&~mask)|(value&mask);
 if(saved){s.bank_spsr[b]=next;return true;}
 if((next^old)&32)throw std::invalid_argument("MSR cannot change T");
 switch_mode(s,next&31);s.cpsr=next;return true;
}
}
