#include "psr.hpp"
#include <iostream>
#include <stdexcept>
using namespace mq3::cpu;
int main(){GuestState s{};s.cpsr=0x1f;s.r[13]=123;s.r[14]=456;s.r[8]=789;
 auto check=[](bool v){if(!v)throw std::runtime_error("PSR test failed");};
 check(execute_psr(s,0xe321f0d2));check(s.cpsr==0xd2&&s.r[13]==0);s.r[13]=321;
 check(execute_psr(s,0xe321f0df));check(s.r[13]==123&&s.r[14]==456);
 switch_mode(s,0x11);check(s.r[8]==0);s.r[8]=987;switch_mode(s,0x12);check(s.r[8]==789&&s.r[13]==321);switch_mode(s,0x11);check(s.r[8]==987);
 check(execute_psr(s,0xe10f0000));check(s.r[0]==s.cpsr);
 s.r[1]=0x60000000;check(execute_psr(s,0xe128f001));check((s.cpsr>>28)==6);
 check(!execute_psr(s,0x1321f0df));check((s.cpsr&31)==0x11);
 s.r[1]=0x13;check(execute_psr(s,0xe161f001));check(execute_psr(s,0xe14f2000));check(s.r[2]==0x13);
 switch_mode(s,0x10);check(execute_psr(s,0xe321f0d2));check((s.cpsr&31)==0x10);
 try{switch_mode(s,0);return 1;}catch(const std::invalid_argument&){}check((s.cpsr&31)==0x10);
 std::cout<<"PSR and banked register tests passed\n";}
