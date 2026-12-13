Bool:=@{false:*;true:*;};keep:=\A:@=>\x:A=>\B:@=>\y:B=>x;p:=keep Bool Bool.true;G:=@p;w:=\B:@=>\y:B=>G.case0 B y;w::(B:@)->(y:B)->G B y Bool.true;
