import { ByteReader } from '../../packages/wire/src/byte-reader';
import { shopState } from '../shop/state';
import { shopFeature } from '../shop';
import { wireNet } from '@/features/wire/net';
// import { secret } from '../shop/secret';
import {
  privateThing,
} from '../shop/private';

export const bagNet = { ByteReader, shopState, shopFeature, wireNet, privateThing };
