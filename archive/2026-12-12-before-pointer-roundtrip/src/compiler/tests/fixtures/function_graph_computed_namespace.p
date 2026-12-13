Nat:=@{zero:*;succ:*->*;};D:=@\a:Nat=>@\b:Nat=>{point:(unused:Nat)->(x:Nat)->* x x;};F:=\n:Nat=>#RETURN (#EXTRACT(D n n));w:=F.point Nat.zero Nat.zero;w::D Nat.zero Nat.zero;
