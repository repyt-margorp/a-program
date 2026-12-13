bool_type := @{ false:*; true:*; };
indexed := \a_type:@=>@\point:a_type=>@\b:bool_type=>@\value:bool_type=>{
	off:(p:a_type)->(v:bool_type)->* p bool_type.false v;
	on:(p:a_type)->(v:bool_type)->* p bool_type.true v;
};
graph := \a_type:@=>@\point:a_type=>@\value:bool_type=>@\item:indexed a_type point bool_type.false value=>{
	off:(p:a_type)->(v:bool_type)->* p v ((indexed a_type).off p v);
};
witness := \a_type:@=>\point:a_type=>\value:bool_type=>\item:indexed a_type point bool_type.false value=>
	item @(p b v self=>(graph a_type) p v self) @off p v=>(graph a_type).off p v;
witness :: (a_type:@)->(point:a_type)->(value:bool_type)->(item:indexed a_type point bool_type.false value)->
	(graph a_type) point value item;
