Nat:=@{zero:*;succ:*->*;};Bool:=@{false:*;true:*;};
NoZero:=@\n:Nat=>{next:(k:Nat)->* (Nat.succ k);};
main:=Nat.zero @(self=>(p:NoZero Nat.zero)->Nat)
	@zero=>(\p:NoZero Nat.zero=>p @next k=>Bool.true)
	@succ n=>(\p:NoZero Nat.zero=>Nat.zero);
main::(p:NoZero Nat.zero)->Nat;
