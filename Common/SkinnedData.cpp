#include "SkinnedData.h"

using namespace DirectX;

Keyframe::Keyframe()
	: TimePos(0.0f),
	Translation(0.0f, 0.0f, 0.0f),
	Scale(1.0f, 1.0f, 1.0f),
	RotationQuat(0.0f, 0.0f, 0.0f, 1.0f)
{
}

Keyframe::~Keyframe()
{
}
 
float BoneAnimation::GetStartTime()const
{
	// Keyframes are sorted by time, so first keyframe gives start time.
	return Keyframes.front().TimePos;
}

float BoneAnimation::GetEndTime()const
{
	// Keyframes are sorted by time, so last keyframe gives end time.
	float f = Keyframes.back().TimePos;

	return f;
}

void BoneAnimation::Interpolate(float t, XMFLOAT4X4& M)const
{
	if( t <= Keyframes.front().TimePos )
	{
		XMVECTOR S = XMLoadFloat3(&Keyframes.front().Scale);
		XMVECTOR P = XMLoadFloat3(&Keyframes.front().Translation);
		XMVECTOR Q = XMLoadFloat4(&Keyframes.front().RotationQuat);

		XMVECTOR zero = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
		XMStoreFloat4x4(&M, XMMatrixAffineTransformation(S, zero, Q, P));
	}
	else if( t >= Keyframes.back().TimePos )
	{
		XMVECTOR S = XMLoadFloat3(&Keyframes.back().Scale);
		XMVECTOR P = XMLoadFloat3(&Keyframes.back().Translation);
		XMVECTOR Q = XMLoadFloat4(&Keyframes.back().RotationQuat);

		XMVECTOR zero = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
		XMStoreFloat4x4(&M, XMMatrixAffineTransformation(S, zero, Q, P));
	}
	else
	{
		for(UINT i = 0; i < Keyframes.size()-1; ++i)
		{
			if( t >= Keyframes[i].TimePos && t <= Keyframes[i+1].TimePos )
			{
				float lerpPercent = (t - Keyframes[i].TimePos) / (Keyframes[i+1].TimePos - Keyframes[i].TimePos);

				XMVECTOR s0 = XMLoadFloat3(&Keyframes[i].Scale);
				XMVECTOR s1 = XMLoadFloat3(&Keyframes[i+1].Scale);

				XMVECTOR p0 = XMLoadFloat3(&Keyframes[i].Translation);
				XMVECTOR p1 = XMLoadFloat3(&Keyframes[i+1].Translation);

				XMVECTOR q0 = XMLoadFloat4(&Keyframes[i].RotationQuat);
				XMVECTOR q1 = XMLoadFloat4(&Keyframes[i+1].RotationQuat);

				XMVECTOR S = XMVectorLerp(s0, s1, lerpPercent);
				XMVECTOR P = XMVectorLerp(p0, p1, lerpPercent);
				XMVECTOR Q = XMQuaternionSlerp(q0, q1, lerpPercent);

				XMVECTOR zero = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
				XMStoreFloat4x4(&M, XMMatrixAffineTransformation(S, zero, Q, P));

				break;
			}
		}
	}
}

float AnimationClip::GetClipStartTime()const
{
	// Find smallest start time over all bones in this clip.
	float t = MathHelper::Infinity;
	for(UINT i = 0; i < BoneAnimations.size(); ++i)
	{
		t = MathHelper::Min(t, BoneAnimations[i].GetStartTime());
	}

	return t;
}

float AnimationClip::GetClipEndTime()const
{
	// Find largest end time over all bones in this clip.
	float t = 0.0f;
	for(UINT i = 0; i < BoneAnimations.size(); ++i)
	{
		t = MathHelper::Max(t, BoneAnimations[i].GetEndTime());
	}

	return t;
}

void AnimationClip::Interpolate(float t, std::vector<XMFLOAT4X4>& boneTransforms)const
{
	for(UINT i = 0; i < BoneAnimations.size(); ++i)
	{
		BoneAnimations[i].Interpolate(t, boneTransforms[i]);
	}
}

float SkinnedData::GetClipStartTime(const std::string& clipName)const
{
	auto clip = mAnimations.find(clipName);
	return clip->second.GetClipStartTime();
}

float SkinnedData::GetClipEndTime(const std::string& clipName)const
{
	auto clip = mAnimations.find(clipName);
	return clip->second.GetClipEndTime();
}

UINT SkinnedData::BoneCount()const
{
	return (UINT)mBoneHierarchy.size();
}

void SkinnedData::Set(std::vector<int>& boneHierarchy, 
		              std::vector<XMFLOAT4X4>& boneOffsets,
		              std::unordered_map<std::string, AnimationClip>& animations)
{
	mBoneHierarchy = boneHierarchy;
	mBoneOffsets   = boneOffsets;
	mAnimations    = animations;
}

bool SkinnedData::HasClip(const std::string& clipName)const
{
	return mAnimations.find(clipName) != mAnimations.end();
}

float SkinnedData::GetClipDuration(const std::string& clipName)const
{
	auto clip = mAnimations.find(clipName);
	if(clip == mAnimations.end())
		return 0.0f;
	return clip->second.GetClipEndTime();
}

void SkinnedData::GetFinalTransforms(const std::vector<AnimationSample>& samples,
                                     std::vector<XMFLOAT4X4>& finalTransforms)const
{
	const UINT numBones = (UINT)mBoneOffsets.size();
	finalTransforms.resize(numBones);
	if(numBones == 0)
		return;

	struct ValidSample
	{
		const AnimationSample* Sample;
		float Weight;
	};

	std::vector<ValidSample> valid;
	float totalWeight = 0.0f;
	for(const AnimationSample& sample : samples)
	{
		if(sample.Weight <= 0.0f)
			continue;
		if(mAnimations.find(sample.Clip) == mAnimations.end())
			continue;
		valid.push_back({ &sample, sample.Weight });
		totalWeight += sample.Weight;
	}

	if(valid.empty())
	{
		// Missing clips must not leave the player in a T-pose; fall back to the
		// first available clip (the loader orders Idle first).
		if(!mAnimations.empty())
		{
			AnimationSample fallback;
			fallback.Clip = HasClip("Idle") ? "Idle" : mAnimations.begin()->first;
			fallback.Time = 0.0f;
			fallback.Weight = 1.0f;
			std::vector<AnimationSample> one = { fallback };
			GetFinalTransforms(one, finalTransforms);
		}
		return;
	}

	std::vector<XMFLOAT4X4> toParentTransforms(numBones);
	for(UINT i = 0; i < numBones; ++i)
	{
		XMVECTOR accumS = XMVectorZero();
		XMVECTOR accumP = XMVectorZero();
		XMVECTOR accumQ = XMVectorZero();
		XMVECTOR refQ = XMVectorZero();
		bool hasRef = false;

		for(const ValidSample& entry : valid)
		{
			const AnimationClip& clip = mAnimations.find(entry.Sample->Clip)->second;
			XMFLOAT4X4 local;
			clip.BoneAnimations[i].Interpolate(entry.Sample->Time, local);

			XMVECTOR S, Q, P;
			XMMatrixDecompose(&S, &Q, &P, XMLoadFloat4x4(&local));

			const float w = entry.Weight / totalWeight;
			accumS = XMVectorAdd(accumS, XMVectorScale(S, w));
			accumP = XMVectorAdd(accumP, XMVectorScale(P, w));

			if(!hasRef)
			{
				refQ = Q;
				accumQ = XMVectorScale(Q, w);
				hasRef = true;
			}
			else
			{
				// Every quaternion must be in the same hemisphere before the
				// weighted sum, otherwise the blend can take the long way round.
				if(XMVectorGetX(XMVector4Dot(refQ, Q)) < 0.0f)
					Q = XMVectorNegate(Q);
				accumQ = XMVectorAdd(accumQ, XMVectorScale(Q, w));
			}
		}

		accumQ = XMQuaternionNormalize(accumQ);
		XMVECTOR origin = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
		XMStoreFloat4x4(&toParentTransforms[i],
		                XMMatrixAffineTransformation(accumS, origin, accumQ, accumP));
	}

	std::vector<XMFLOAT4X4> toRootTransforms(numBones);
	toRootTransforms[0] = toParentTransforms[0];
	for(UINT i = 1; i < numBones; ++i)
	{
		int parentIndex = mBoneHierarchy[i];
		if(parentIndex < 0 || parentIndex >= (int)i)
		{
			toRootTransforms[i] = toParentTransforms[i];
			continue;
		}

		XMMATRIX toParent = XMLoadFloat4x4(&toParentTransforms[i]);
		XMMATRIX parentToRoot = XMLoadFloat4x4(&toRootTransforms[parentIndex]);
		XMMATRIX toRoot = XMMatrixMultiply(toParent, parentToRoot);
		XMStoreFloat4x4(&toRootTransforms[i], toRoot);
	}

	for(UINT i = 0; i < numBones; ++i)
	{
		XMMATRIX offset = XMLoadFloat4x4(&mBoneOffsets[i]);
		XMMATRIX toRoot = XMLoadFloat4x4(&toRootTransforms[i]);
		XMMATRIX finalTransform = XMMatrixMultiply(offset, toRoot);
		XMStoreFloat4x4(&finalTransforms[i], XMMatrixTranspose(finalTransform));
	}
}
 
void SkinnedData::GetFinalTransforms(const std::string& clipName, float timePos,  std::vector<XMFLOAT4X4>& finalTransforms)const
{
	UINT numBones = (UINT)mBoneOffsets.size();

	std::vector<XMFLOAT4X4> toParentTransforms(numBones);

	// Interpolate all the bones of this clip at the given time instance.
	auto clip = mAnimations.find(clipName);
	clip->second.Interpolate(timePos, toParentTransforms);

	//
	// Traverse the hierarchy and transform all the bones to the root space.
	//

	std::vector<XMFLOAT4X4> toRootTransforms(numBones);

	// The root bone has index 0.  The root bone has no parent, so its toRootTransform
	// is just its local bone transform.
	toRootTransforms[0] = toParentTransforms[0];

	// Now find the toRootTransform of the children.
	for(UINT i = 1; i < numBones; ++i)
	{
		XMMATRIX toParent = XMLoadFloat4x4(&toParentTransforms[i]);

		int parentIndex = mBoneHierarchy[i];
		XMMATRIX parentToRoot = XMLoadFloat4x4(&toRootTransforms[parentIndex]);

		XMMATRIX toRoot = XMMatrixMultiply(toParent, parentToRoot);

		XMStoreFloat4x4(&toRootTransforms[i], toRoot);
	}

	// Premultiply by the bone offset transform to get the final transform.
	for(UINT i = 0; i < numBones; ++i)
	{
		XMMATRIX offset = XMLoadFloat4x4(&mBoneOffsets[i]);
		XMMATRIX toRoot = XMLoadFloat4x4(&toRootTransforms[i]);
        XMMATRIX finalTransform = XMMatrixMultiply(offset, toRoot);
		XMStoreFloat4x4(&finalTransforms[i], XMMatrixTranspose(finalTransform));
	}
}