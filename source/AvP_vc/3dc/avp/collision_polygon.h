#ifndef AVP_COLLISION_POLYGON_H
#define AVP_COLLISION_POLYGON_H

struct ColPolyTag
{
	int NumberOfVertices;
	VECTORCH PolyPoint[4];
    VECTORCH PolyNormal;
	DISPLAYBLOCK *ParentObject;
};

#endif
