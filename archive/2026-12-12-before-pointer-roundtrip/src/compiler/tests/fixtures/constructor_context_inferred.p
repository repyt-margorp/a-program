Nat:=@{zero:*;succ:*->*;};
Edge:=@\a:Nat=>@\b:Nat=>{same:(k:Nat)->* k (Nat.succ k);more:(x:Nat)->(k:Nat)->* x (Nat.succ k);};
use:=\P:Nat->@=>\f:(k:Nat)->P k=>\n:Nat=>\q:P n=>\m:Nat=>\s:Edge m (Nat.succ n)=>s @same k=>q @more x k=>f x;
use::(P:Nat->@)->((k:Nat)->P k)->(n:Nat)->P n->(m:Nat)->Edge m (Nat.succ n)->P m;
main:=use (\n:Nat=>Nat) (\n:Nat=>Nat.succ n) Nat.zero (Nat.succ Nat.zero) Nat.zero (Edge.same Nat.zero);expected:=Nat.succ Nat.zero;
second:=use (\n:Nat=>Nat) (\n:Nat=>Nat.succ n) Nat.zero (Nat.succ Nat.zero) (Nat.succ Nat.zero) (Edge.more (Nat.succ Nat.zero) Nat.zero);second_expected:=Nat.succ (Nat.succ Nat.zero);
