bool_type := @{ false:*; true:*; };
unit_type := @{ unit:*; };
family := \b:bool_type=>b @(self=>@) @false=>bool_type @true=>unit_type;
indexed := @\b:bool_type=>@\v:family b=>{
	off:(x:bool_type)->* bool_type.false x;
	on:(x:unit_type)->* bool_type.true x;
};
graph := @\v:bool_type=>@\d:indexed bool_type.false v=>{ off:(x:bool_type)->* x (indexed.off x); };
witness := \v:bool_type=>\d:indexed bool_type.false v=>d @(b value self=>graph value self) @off x=>graph.off x;
witness :: (v:bool_type)->(d:indexed bool_type.false v)->graph v d;
