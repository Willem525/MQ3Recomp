#include "rom_identity.hpp"
#include <iostream>
#include <vector>
int main(){
 using mq3::sha256;
 if(sha256({})!="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")return 1;
 std::vector<std::uint8_t> abc={'a','b','c'};
 if(sha256(abc)!="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")return 2;
 std::vector<std::uint8_t> million(1000000,'a');
 if(sha256(million)!="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")return 3;
 std::cout<<"SHA-256 known vectors passed\n";
}
