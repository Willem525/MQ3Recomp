#include "memory_operation.hpp"
#include <iostream>
using namespace mq3;
extern "C" {void mq3_call(cpu::GuestState*);void mq3_exit(cpu::GuestState*);void mq3_bx(cpu::GuestState*);void mq3_mov(cpu::GuestState*);void mq3_loop(cpu::GuestState*);void mq3_return(cpu::GuestState*);}
struct Entry {unsigned pc; bool thumb; void (*fn)(cpu::GuestState*); unsigned next;};
constexpr Entry entries[]={{0,false,mq3_call,0},{4,false,mq3_exit,0},{32,false,mq3_bx,0},{64,true,mq3_mov,66},{66,true,mq3_loop,0},{70,true,mq3_return,0}};
int main(){
 auto store=x64::bind_memory_operation({14,2,0,0,3});
 auto load=x64::bind_memory_operation({14,2,3,0,7});
 for(auto base:{cpu::GuestMemory::kEwramBase,cpu::GuestMemory::kIwramBase}) for(unsigned n=0;n<100;++n){
 cpu::GuestState s; cpu::GuestMemory m; s.r[1]=65;s.r[2]=base;
 unsigned count=0;
 while(s.r[15]!=80 && count<20){
 const Entry* found=nullptr; for(auto& e:entries) if(e.pc==s.r[15] && e.thumb==bool(s.cpsr&32)) {found=&e;break;}
 if(!found)return 1; found->fn(&s); if(found->next)s.r[15]=found->next; ++count;
 }
 if(count!=8 || s.r[15]!=80 || s.r[0]!=0 || s.r[14]!=4 || s.cpsr!=0x60000000)return 2;
 s.r[0]=n+1;store(s,m);load(s,m);if(s.r[3]!=n+1 || m.read32(base).value!=n+1)return 3;
 }
 std::cout<<"200 static mixed ARM/Thumb and RAM runs passed\n";
}
