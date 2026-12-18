#pragma once

#include "DiaCore/Core/Assert.h"

#include <vector>

namespace Dia
{
	namespace Core
	{
		namespace Containers
		{
			//------------------------------------------------------------------------------------
			// GrowableArray<T>: heap-backed array that grows on demand, with the DynamicArrayC
			// method names so a fixed DynamicArrayC<T, N> member can be swapped in place.
			//
			// Use it where N was a worst-case ceiling on a struct that is copied or lives on the
			// stack (an empty GrowableArray is 24 bytes; a DynamicArrayC<T, N> is N * sizeof(T)).
			// Unlike DynamicArrayC it is never full: Add always succeeds, IsFull() is always false.
			// Copies are deep (value semantics); moves steal the buffer.
			//------------------------------------------------------------------------------------
			template <class T>
			class GrowableArray
			{
			public:
				typedef T			ValueType;
				typedef T&			Reference;
				typedef const T&	ConstReference;

				GrowableArray() = default;

				bool			IsEmpty		() const { return mData.empty(); }
				bool			IsFull		() const { return false; }
				unsigned int	Size		() const { return static_cast<unsigned int>(mData.size()); }
				unsigned int	Capacity	() const { return static_cast<unsigned int>(mData.capacity()); }
				void			Reserve		(unsigned int capacity) { mData.reserve(capacity); }

				Reference		operator[]	(int index)					{ return At(static_cast<unsigned int>(index)); }
				ConstReference	operator[]	(int index) const			{ return At(static_cast<unsigned int>(index)); }
				Reference		operator[]	(unsigned int index)		{ return At(index); }
				ConstReference	operator[]	(unsigned int index) const	{ return At(index); }

				Reference		At			(unsigned int index)		{ DIA_ASSERT(index < mData.size(), "Index outside current size"); return mData[index]; }
				ConstReference	At			(unsigned int index) const	{ DIA_ASSERT(index < mData.size(), "Index outside current size"); return mData[index]; }
				Reference		Front		()							{ DIA_ASSERT(!mData.empty(), "Array is empty"); return mData.front(); }
				ConstReference	Front		() const					{ DIA_ASSERT(!mData.empty(), "Array is empty"); return mData.front(); }
				Reference		Back		()							{ DIA_ASSERT(!mData.empty(), "Array is empty"); return mData.back(); }
				ConstReference	Back		() const					{ DIA_ASSERT(!mData.empty(), "Array is empty"); return mData.back(); }

				// std::vector::push_back handles a value that aliases one of our own elements.
				void			Add			(ConstReference value)		{ mData.push_back(value); }
				void			AddDefault	()							{ mData.emplace_back(); }
				// Inserts value before index; index == Size() appends.
				void			AddAt		(ConstReference value, unsigned int index)
				{
					DIA_ASSERT(index <= mData.size(), "Index is outside of current size");
					mData.insert(mData.begin() + index, value);
				}

				void			Remove		()							{ DIA_ASSERT(!mData.empty(), "Array is empty"); mData.pop_back(); }
				void			RemoveAt	(unsigned int index)		{ DIA_ASSERT(index < mData.size(), "Index is outside of current size"); mData.erase(mData.begin() + index); }
				void			RemoveAll	()							{ mData.clear(); }

				// Returns the index of the first element equal to value, or -1.
				int				FindIndex	(ConstReference value) const
				{
					for (size_t i = 0; i < mData.size(); ++i)
					{
						if (mData[i] == value) { return static_cast<int>(i); }
					}
					return -1;
				}

				bool			operator==	(const GrowableArray<T>& other) const { return mData == other.mData; }
				bool			operator!=	(const GrowableArray<T>& other) const { return !(*this == other); }

			private:
				std::vector<T> mData;
			};
		}
	}
}
