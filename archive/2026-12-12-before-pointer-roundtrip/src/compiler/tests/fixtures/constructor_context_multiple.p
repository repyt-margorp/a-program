Nat:=@{zero:*;succ:*->*;};
Eq:=\A:@=>@\x:A=>@\y:A=>{refl:(z:A)->* z z;};
Step:=@\n:Nat=>{step:(k:Nat)->* (Nat.succ k);};
use:=\P:Nat->@=>\f:(k:Nat)->(x:P k)->Eq (P k) x x->Nat=>\n:Nat=>\q:P n=>\e:Eq (P n) q q=>\s:Step (Nat.succ n)=>s @(at self=>Nat) @step k=>f k q e;
main:=use (\n:Nat=>Nat) (\k:Nat=>\x:Nat=>\e:Eq Nat x x=>Nat.succ x) Nat.zero (Nat.succ Nat.zero) ((Eq Nat).refl (Nat.succ Nat.zero)) (Step.step Nat.zero);expected:=Nat.succ (Nat.succ Nat.zero);
