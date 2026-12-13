/* Recursive context refinement through ordinary native induction. */
Bool:=@{false:*;
true:*;};
Tree:=@\A:@=>{leaf:(B:@)->* B;
node:(B:@)->((k:B)->* B)->* B;};
fold:=\A:@=>\f:A->A=>\x:A=>\t:Tree A=>t @(B self=>B) @leaf=>f x @node down=>*down x;
fold::(A:@)->(A->A)->A->Tree A->A;
flip:=\b:Bool=>b @false=>Bool.true @true=>Bool.false;
sample:=Tree.node Bool (&(\k:Bool=>Tree.leaf Bool));
result:=fold Bool flip Bool.false sample;
result::Bool;
expected:=Bool.true;
