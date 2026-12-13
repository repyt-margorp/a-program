// The expected constructor argument type guides an empty indexed elimination.
Nat:=@{zero:*;succ:*->*;};
Bool:=@{false:*;true:*;};
NoZero:=@\n:Nat=>{next:(k:Nat)->* (Nat.succ k);};
Wanted:=@{mk:((p:NoZero Nat.zero)->Nat)->*;};
main:=Wanted.mk (&(\p:NoZero Nat.zero=>p @next k=>Bool.true));
main::Wanted;
result:=main @mk f=>Nat.succ Nat.zero;
result::Nat;
expected:=Nat.succ Nat.zero;
