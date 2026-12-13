Nat:=@{zero:*;succ:*->*;};
Loop:=@{node:*->*;};
combine:=\x:Nat=>\y:Nat=>Nat.succ y;
count:=\x:Loop=>x @node child=>{a:=*child;b:=*child;combine a b;};
count::Loop->Nat;
main:=count;
