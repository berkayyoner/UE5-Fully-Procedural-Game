Fitting the anatomy layers (SK_AnatomyMuscle, SK_AnatomyBones) under a changed body (ANALYSIS 17.17). Run from a work
folder holding these scripts; every step is repeatable for the next body change.

1. Export, with the editor closed (one commandlet at a time):
   UnrealEditor-Cmd Aedir.uproject -run=AedirImportModels -ExportBody=<dir>\body.json        (the new body)
       ... -BodyMesh=<face mesh> -ExportBody=<dir>\face.json
       ... -BodyMesh=/Game/Aedir/Characters/Anatomy/SK_AnatomyMuscle.SK_AnatomyMuscle -ExportBody=<dir>\muscle.json
       ... -BodyMesh=/Game/Aedir/Characters/Anatomy/SK_AnatomyBones.SK_AnatomyBones -ExportBody=<dir>\bones.json
   oldbody.json is the body the layers fit now (same topology as the new one).
   UnrealEditor-Cmd Aedir.uproject -run=AedirMeshPoints -Mesh=<layer> -Dump=<dir>\md_<layer>.txt   (source points)
2. measure.py <dir> muscle.json bones.json        the depth table per region (BODY=oldbody.json for the old body)
3. blender -b --factory-startup -P wrap_blender.py -- <dir> <layer>_soft.npy <layer>_wrap.npy 4
   (<layer>_soft.npy: the layer's points from <layer>.json; Surface Deform from the old skin onto the new one)
4. post.py <layer> <layer>_wrap.npy <layer>_bind.npy <min depth: muscle 0.3, bones 0.6>
   tomd.py <layer> <layer>_bind.npy md_<layer>.txt set_<layer>.txt
5. Back up the assets, then -run=AedirMeshPoints -Mesh=<layer> -Set=<dir>\set_<layer>.txt (keeps triangles, UVs,
   weights, slots and bones; rebuilds and saves). Export the layers again and check with measure.py, head.py, poses.py.
