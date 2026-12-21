#include "guest_cpu.hpp"
#include <iostream>
extern "C" void mq3_linked_block(mq3::cpu::GuestState*);
int main(){
 for(unsigned n=1;n<=100;++n){
 mq3::cpu::GuestState s; s.r[0]=n;
 for(unsigned i=0;i<n;++i){
 mq3_linked_block(&s);
 if(s.r[0]!=n-i-1 || s.r[15]!=(i+1==n?8u:0u)) return 2;
 if((s.cpsr&0xF0000000u)!=(i+1==n?0x60000000u:0x20000000u)) return 3;
 }
 }
 std::cout<<"100 statically linked native loop runs passed\n";
}
