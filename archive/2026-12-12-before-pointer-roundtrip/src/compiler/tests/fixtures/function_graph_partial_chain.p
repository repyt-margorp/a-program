Bool:=@{false:*;true:*;};keep:=\A:@=>\x:A=>\B:@=>\y:B=>x;p:=keep Bool;q:=p Bool.true;G:=@q;w:=\B:@=>\y:B=>G.case0 B y;w::(B:@)->(y:B)->G B y Bool.true;
